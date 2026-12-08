#pragma once
#include "pch.h"
#include "NES/NesConsole.h"
#include "NES/NesConstants.h"
#include "NES/APU/NesApu.h"
#include "NES/Mappers/Unlicensed/AudioTape.h"
#include "Shared/Emulator.h"
#include "Shared/MessageManager.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/ISerializable.h"
#include "Utilities/Serializer.h"
#include "Utilities/Audio/AudioFileReader.h"

//The cassette player beside a learning machine: the tape's right channel on one bit of an input
//port (each machine's own - the mapper reads GetBit into it), its left channel - a lesson's speech -
//to the speaker, as the player's own speaker would give it. The audio-visual tapes' players in
//the YuXing, BT-686 and PEC machines and their cards are the PLQ card's program moved onto each
//machine's tape input, so the same recordings play on them.
//A tape goes in stopped, as a cassette does: from the file the machine was last given (for this
//ROM, across power cycles), else "<rom name>.<audio>" beside the ROM or in the disk folder, else
//opened from the UI while the machine runs - that one plays at once. Play/pause and the seek
//shortcuts work it; the machine's disk shortcuts stay with its floppy drive.
class TapeDeck : public ISerializable
{
private:
	Emulator* _emu = nullptr;
	NesConsole* _console = nullptr;
	shared_ptr<AudioTape> _tape;
	bool _checked = false;
	bool _playing = false;
	uint64_t _tick = 0;
	uint32_t _acc = 0;

	int16_t _speechPrev = 0;
	int16_t _speechCur = 0;
	uint8_t _speechStep = 0;
	int16_t _lastOutput = 0;

	inline static string _persistedRom;
	inline static string _persistedPath;

	string GetConfiguredFolder()
	{
		const char* folder = _console->GetNesConfig().BbkDiskFolder;
		return folder[0] ? string(folder) : string();
	}

	void Load(const string& path, bool play)
	{
		_tape = AudioTape::Open(path, _emu);
		_tick = 0;
		_playing = play;
		_persistedRom = _emu->GetRomInfo().RomFile.GetFilePath();
		_persistedPath = path;
	}

	void Check()
	{
		//The console clocks the CPU through its power-on reset before the rom's path is filled in
		string romPath = _emu->GetRomInfo().RomFile.GetFilePath();
		if(romPath.empty()) {
			return;
		}
		_checked = true;

		if(_persistedRom == romPath && !_persistedPath.empty() && ifstream(_persistedPath)) {
			Load(_persistedPath, false);
			MessageManager::Log("[Tape] Loaded " + _persistedPath);
			return;
		}

		string baseName = FolderUtilities::GetFilename(romPath, false);
		vector<string> folders = { FolderUtilities::GetFolderName(romPath) };
		string configured = GetConfiguredFolder();
		if(!configured.empty() && configured != folders[0]) {
			folders.push_back(configured);
		}
		for(string& folder : folders) {
			for(const string& ext : AudioFileReader::GetExtensions()) {
				string path = FolderUtilities::CombinePath(folder, baseName + ext);
				if(ifstream(path)) {
					Load(path, false);
					MessageManager::Log("[Tape] Loaded " + path);
					return;
				}
			}
		}
	}

	void Output(int16_t out)
	{
		if(out != _lastOutput) {
			_console->GetApu()->AddExpansionAudioDelta(AudioChannel::VRC7, out - _lastOutput);
			_lastOutput = out;
		}
	}

	//One tick of the 176.4KHz clock the tape is read at
	void Tick()
	{
		if(_playing) {
			if(_tape->IsPast(_tick)) {
				_playing = false;
				MessageManager::DisplayMessage("Tape", "End of tape");
			} else {
				_tick++;
			}
		}

		//The speech, ramped across the ticks between its samples; a stopped tape fades out rather
		//than holding the level it stopped on
		if(++_speechStep == AudioTape::TicksPerSpeechSample) {
			_speechStep = 0;
			_speechPrev = _speechCur;
			_speechCur = _playing ? _tape->GetSpeech(_tick / AudioTape::TicksPerSpeechSample) : (int16_t)(_speechCur * 15 / 16);
		}
		if(_console->GetApu()->IsApuEnabled()) {
			int32_t level = _speechPrev + (_speechCur - _speechPrev) * _speechStep / (int32_t)AudioTape::TicksPerSpeechSample;
			//On the VRC7 slot, the one expansion channel mixed at 1x (see BbkLpcAudio)
			Output((int16_t)(level >> 3));
		}
	}

public:
	void Init(Emulator* emu, NesConsole* console)
	{
		_emu = emu;
		_console = console;
		_checked = false;
	}

	//Every CPU cycle
	void Clock()
	{
		if(!_checked) {
			Check();
		}
		if(!_tape) {
			return;
		}
		uint32_t clockRate = NesConstants::GetClockRate(_console->GetRegion());
		_acc += AudioTape::TickRate;
		while(_acc >= clockRate) {
			_acc -= clockRate;
			Tick();
		}
	}

	bool HasTape() { return (bool)_tape; }

	//The data line: 1 where the comparator sees the right channel low (see AudioTape); quiet when
	//the tape is stopped
	bool GetBit() { return _playing && _tape && _tape->GetBit(_tick); }

	string GetPath() { return _tape ? _tape->GetPath() : ""; }

	//Putting a tape in starts it from the beginning, as pressing play on a rewound cassette does
	void Insert(const string& path)
	{
		auto lock = _emu->AcquireLock();
		_checked = true;
		_acc = 0;
		Load(path, true);
		MessageManager::DisplayMessage("Tape", "Playing " + FolderUtilities::GetFilename(path, true));
	}

	void Eject()
	{
		auto lock = _emu->AcquireLock();
		if(_tape) {
			MessageManager::DisplayMessage("Tape", "Tape ejected: " + FolderUtilities::GetFilename(_tape->GetPath(), true));
		}
		_tape.reset();
		_playing = false;
		_checked = true;
		_persistedRom.clear();
		_persistedPath.clear();
		_speechPrev = _speechCur = 0;
		Output(0);
	}

	void PlayPause()
	{
		auto lock = _emu->AcquireLock();
		if(!_tape) {
			return;
		}
		if(!_playing && _tape->IsPast(_tick)) {
			_tick = 0;
		}
		_playing = !_playing;
		MessageManager::DisplayMessage("Tape", _playing ? "Play" : "Pause");
	}

	void Seek(int seconds)
	{
		auto lock = _emu->AcquireLock();
		if(!_tape) {
			return;
		}
		int64_t tick = std::max<int64_t>((int64_t)_tick + (int64_t)seconds * AudioTape::TickRate, 0);
		uint64_t length = _tape->GetLength();
		if(length && (uint64_t)tick > length) {
			tick = (int64_t)length;
		}
		_tick = (uint64_t)tick;
		uint32_t pos = (uint32_t)(_tick / AudioTape::TickRate);
		MessageManager::DisplayMessage("Tape", std::to_string(pos / 60) + ":" + (pos % 60 < 10 ? "0" : "") + std::to_string(pos % 60));
	}

	void Serialize(Serializer& s) override
	{
		SV(_playing);
		SV(_tick);
		SV(_acc);
		SV(_speechPrev);
		SV(_speechCur);
		SV(_speechStep);
		SV(_lastOutput);
	}
};

//A machine with a cassette input that a TapeDeck feeds (NesConsole finds it through this)
class ITapePort
{
public:
	virtual ~ITapePort() = default;
	//Null when this model has no tape input
	virtual TapeDeck* GetTapeDeck() = 0;
};
