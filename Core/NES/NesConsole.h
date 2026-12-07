#pragma once
#include "pch.h"
#include "NES/Mappers/CdSegmentIndex.h"
#include "NES/Mappers/CdVideoPlayer.h"

#include "Shared/SettingTypes.h"
#include "Shared/Interfaces/IConsole.h"
#include "Debugger/DebugTypes.h"
#include "Utilities/safe_ptr.h"

class Emulator;
class NesCpu;
class BaseNesPpu;
class NesApu;
class NesMemoryManager;
class NesControlManager;
class BaseMapper;
class EmuSettings;
class NesSoundMixer;
class BaseVideoFilter;
class BaseControlManager;
class HdAudioDevice;
class HdPackBuilder;
class Epsm;
struct HdPackData;
struct HdPackBuilderOptions;

enum class DebugEventType;
enum class EventType;
enum class ConsoleRegion;
enum class GameInputType;
enum class GameSystem;

class TapeDeck;
class NesConsole final : public IConsole
{
private:
	Emulator* _emu = nullptr;

	unique_ptr<NesConsole> _vsSubConsole;
	NesConsole* _vsMainConsole = nullptr;

	unique_ptr<NesCpu> _cpu;
	unique_ptr<BaseNesPpu> _ppu;
	unique_ptr<NesApu> _apu;
	unique_ptr<NesMemoryManager> _memoryManager;
	unique_ptr<BaseMapper> _mapper;
	unique_ptr<NesControlManager> _controlManager;
	unique_ptr<NesSoundMixer> _mixer;
	unique_ptr<CdVideoPlayer> _discVideo;
	//What the last frame showed, so a flip between the video and the machine's own screen
	//gets the filter changed - see IsDiscVideoOnScreen
	bool _discVideoOnScreen = false;

	//The video's place in a saved state, and putting it back on load - see CdVideoPlayer::Restore
	void SerializeDiscVideo(Serializer& s);
	bool RestoreDiscVideo();
	//A loaded state's video, waiting for a disc to play it from - see RestoreDiscVideo
	CdVideoPlayer::PlayState _pendingDiscVideo;
	bool _discVideoRestorePending = false;

	safe_ptr<HdPackData> _hdData;
	unique_ptr<HdAudioDevice> _hdAudioDevice;
	unique_ptr<HdPackBuilder> _hdPackBuilder;

	ConsoleRegion _region = ConsoleRegion::Auto;

	bool _nextFrameOverclockDisabled = false;

	void UpdateRegion(bool forceUpdate = false);
	void LoadHdPack(VirtualFile& romFile);

	template<bool isDualSystem> void InternalRunFrame();

	void InitializeInputDevices(GameInputType inputType, GameSystem system, BaseMapper* mapper);

	void StartRecordingHdPack(HdPackBuilderOptions options);
	void StopRecordingHdPack();

public:
	NesConsole(Emulator* emulator);
	~NesConsole();

	static vector<string> GetSupportedExtensions() { return { ".nes", ".fds", ".unif", ".unf", ".nsf", ".nsfe", ".studybox", ".qd", ".cdv" }; }
	static vector<string> GetSupportedSignatures() { return { "NES\x1a", "FDS\x1a", "\x1*NINTENDO-HVC*", "NESM\x1a", "NSFE", "UNIF", "STBX", "FC GAMES" }; }

	NesCpu* GetCpu() { return _cpu.get(); }
	BaseNesPpu* GetPpu() { return _ppu.get(); }
	NesApu* GetApu() { return _apu.get(); }
	NesMemoryManager* GetMemoryManager() { return _memoryManager.get(); }
	BaseMapper* GetMapper() { return _mapper.get(); }
	//Width of the PPU address space for the debugger (14 bits on a 2C02, wider on some
	//clones). Forwarded from the mapper so callers do not need the mapper definition.
	uint32_t GetPpuAddressSpaceSize();

	//Returns the list of swappable disk image names for BBK games (empty for anything else).
	//currentIndex is set to the inserted disk's index, or -1 when none/not applicable.
	vector<string> GetBbkDiskList(int32_t& currentIndex);
	string GetInsertedDiskPath();
	bool IsBbkGame();
	bool HasSuborFloppy();
	bool HasPec9588Floppy();
	bool IsTapeCard();
	bool IsBt686();
	//The BT-686's main board: -1 for another machine, else bit 0 = the older board (Earlier),
	//bit 1 = the opened file (a built-in ROM) decides it rather than the setting
	int GetBt686Board();
	int GetTapeCardKind();
	//The tape player on a machine's own cassette input, if it has one (see TapeDeck)
	TapeDeck* GetTapeDeck();
	static int ChooseTapeCardKind(const string& path);
	void InsertTape(const string& path);
	string GetVideoDiscPath();
	vector<CdVideoReel> GetVideoReels();

	//The disc's own video, decoded here rather than handed to a player outside. Clocked once
	//a frame; returns the picture to show in place of the machine's own, or null when the
	//machine has its screen.
	void ClockDiscVideo();
	//The picture as it stands, without moving the stream on - the PPU asks while building a
	//frame, which is not the same clock as the one the stream runs on
	uint32_t* GetDiscVideoFrame();
	CdVideoPlayer* GetDiscVideoPlayer() { return _discVideo.get(); }
	//Whether a video is playing AND is what the screen shows. A machine can put its own
	//screen up in front of one that keeps playing - see DrPcJrMapper::IsOwnScreenOverVideo.
	bool IsDiscVideoOnScreen();
	bool WantsDiscVideoOnScreen();

	//The sound belonging to a video that is on screen, if one is - see NesSoundMixer
	bool TakeDiscAudio(int16_t*& samples, uint32_t& sampleCount, uint32_t& sampleRate, uint32_t elapsedSamples, uint32_t elapsedRate);
	bool HasVideoPlayRequest();
	bool TakeVideoPlayRequest(uint8_t& track, uint32_t& startMsf, uint32_t& endMsf);
	void EndVideoPlayback(bool completed);
	NesSoundMixer* GetSoundMixer() { return _mixer.get(); }
	Emulator* GetEmulator();
	NesConfig& GetNesConfig();

	void ProcessCpuClock();
	uint8_t GetOpenBus();

	Epsm* GetEpsm();

	NesConsole* GetVsMainConsole();
	NesConsole* GetVsSubConsole();
	bool IsVsMainConsole();
	void RunVsSubConsole();

	void SetNextFrameOverclockStatus(bool disabled);

	// Inherited via IConsole
	void Serialize(Serializer& s) override;
	optional<SaveStateCompatInfo> ValidateSaveStateCompatibility(Serializer& s, ConsoleType stateConsoleType) override;
	void Reset() override;
	LoadRomResult LoadRom(VirtualFile& romFile) override;
	void RunFrame() override;
	BaseControlManager* GetControlManager() override;
	double GetFps() override;
	uint32_t GetFrameCount() override;
	PpuFrameInfo GetPpuFrame() override;
	ConsoleRegion GetRegion() override;
	ConsoleType GetConsoleType() override;
	vector<CpuType> GetCpuTypes() override;

	AddressInfo GetAbsoluteAddress(AddressInfo& relAddress) override;
	AddressInfo GetRelativeAddress(AddressInfo& absAddress, CpuType cpuType) override;
	void GetConsoleState(BaseState& state, ConsoleType consoleType) override;

	uint64_t GetMasterClock() override;
	uint32_t GetMasterClockRate() override;

	void SaveBattery() override;

	ShortcutState IsShortcutAllowed(EmulatorShortcut shortcut, uint32_t shortcutParam) override;

	BaseVideoFilter* GetVideoFilter(bool getDefaultFilter) override;

	string GetHash(HashType hashType) override;
	RomFormat GetRomFormat() override;
	AudioTrackInfo GetAudioTrackInfo() override;
	void ProcessAudioPlayerAction(AudioPlayerActionParams p) override;
	uint8_t DebugRead(uint16_t addr);
	void DebugWrite(uint16_t addr, uint8_t value, bool disableSideEffects);
	uint8_t DebugReadVram(uint16_t addr);
	void DebugWriteVram(uint16_t addr, uint8_t value);

	void ProcessCheatCode(InternalCheatCode& code, uint32_t addr, uint8_t& value) override;
	void InitializeRam(void* data, uint32_t length);
	DipSwitchInfo GetDipSwitchInfo() override;

	void ProcessNotification(ConsoleNotificationType type, void* parameter) override;
};
