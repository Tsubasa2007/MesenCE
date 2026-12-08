#pragma once
#include "pch.h"
#include "Shared/Audio/AudioInput.h"
#include "Shared/Emulator.h"
#include "Shared/Movies/MovieManager.h"

//One listener to the PC's sound input (see AudioInput), read at a clock of the emulation's own:
//each Next() is one tick of it, and takes whatever input samples that tick has passed.
//The emulation runs at its own pace and the input at real time, so the reader waits for a short
//stretch of input before it starts, drops what piles up past a fifth of a second (a pause, a slow
//frame), and holds the last sample, fading, when the emulation gets ahead (fast-forward).
//Live input is not part of a recording: while a movie plays, the reader hears silence, and the
//device is only opened at the first read outside one.
class AudioInputReader
{
	static constexpr uint32_t StartDelay = AudioInput::SampleRate / 20;
	static constexpr uint32_t MaxDelay = AudioInput::SampleRate / 5;

	Emulator* _emu = nullptr;
	bool _open = false;
	bool _acquired = false;
	bool _started = false;
	uint32_t _acc = 0;
	int16_t _left = 0;
	int16_t _right = 0;

	void Take(uint32_t frames)
	{
		AudioInput* input = _emu->GetAudioInput();
		uint32_t buffered = input->GetBuffered();
		if(!_started) {
			if(buffered < StartDelay) {
				return;
			}
			_started = true;
		}
		if(buffered > MaxDelay) {
			input->Skip(buffered - StartDelay);
		}
		int16_t buffer[64 * 2];
		while(frames > 0) {
			uint32_t n = input->Pop(buffer, std::min<uint32_t>(frames, 64));
			if(n == 0) {
				//Ahead of the input: hold, fading, and wait for a new stretch before going on
				_left = (int16_t)(_left * 15 / 16);
				_right = (int16_t)(_right * 15 / 16);
				_started = false;
				return;
			}
			_left = buffer[(n - 1) * 2];
			_right = buffer[(n - 1) * 2 + 1];
			frames -= n;
		}
	}

public:
	~AudioInputReader()
	{
		Close();
	}

	void Open(Emulator* emu)
	{
		if(_open) {
			return;
		}
		_emu = emu;
		_open = true;
		_started = false;
		_acc = 0;
		_left = _right = 0;
	}

	void Close()
	{
		if(!_open) {
			return;
		}
		_open = false;
		if(_acquired) {
			_acquired = false;
			_emu->GetAudioInput()->Release();
		}
	}

	bool IsOpen() { return _open; }

	//Open, with a device behind it, and not replaying a movie
	bool IsLive()
	{
		return _open && _emu->GetAudioInput()->HasDevice() && !_emu->GetMovieManager()->Playing();
	}

	//The input at the next tick of a clock running at the given rate
	void Next(uint32_t rate, int16_t& left, int16_t& right)
	{
		if(!IsLive()) {
			left = right = 0;
			return;
		}
		if(!_acquired) {
			_acquired = true;
			_emu->GetAudioInput()->Acquire();
		}
		_acc += AudioInput::SampleRate;
		if(_acc >= rate) {
			uint32_t frames = _acc / rate;
			_acc -= frames * rate;
			Take(frames);
		}
		left = _left;
		right = _right;
	}
};
