#include "Common.h"
#include "Core/Shared/Emulator.h"
#include "Core/Shared/EmuSettings.h"
#include "Core/Shared/Video/VideoDecoder.h"
#include "Core/Shared/Video/VideoRenderer.h"
#include "Core/Shared/SystemActionManager.h"
#include "Core/Shared/MessageManager.h"
#include "Core/Shared/SaveStateManager.h"
#include "Core/Shared/Interfaces/INotificationListener.h"
#include "Core/Shared/KeyManager.h"
#include "Core/Shared/ShortcutKeyHandler.h"
#include "Core/Shared/TimingInfo.h"
#include "Core/Shared/CheatManager.h"
#include "Core/Shared/DebuggerRequest.h"
#include "Core/Netplay/GameClient.h"
#include "Utilities/ArchiveReader.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/StringUtilities.h"
#include "Core/NES/NesConsole.h"
#include "Core/NES/BaseMapper.h"
#include "Core/NES/Mappers/CardSlots.h"
#include "Core/NES/Mappers/Unlicensed/AudioTape.h"
#include "Core/NES/Mappers/Bbk/BbkFdc.h"
#include "Core/NES/Mappers/Yuxing/YuxingWebBridge.h"
#include "Core/NES/Mappers/Yuxing/YuxingServerData.h"
#include "Core/NES/Mappers/CdSegmentIndex.h"
#include "InteropNotificationListeners.h"

#ifdef _WIN32
	#include "Windows/Renderer.h"
	#include "Windows/SoundManager.h"
	#include "Windows/WasapiCapture.h"
	#include "Windows/WindowsKeyManager.h"
	#include "Windows/WindowsMouseManager.h"
#elif __APPLE__
	#include "Sdl/SdlSoundManager.h"
	#include "MacOS/MacOSKeyManager.h"
	#include "MacOS/MacOSMouseManager.h"
#else
	#include "Linux/LinuxOglRenderer.h"
	#include "Sdl/SdlSoundManager.h"
	#include "Linux/LinuxKeyManager.h"
	#include "Linux/LinuxMouseManager.h"
#endif

#include "Shared/Video/SoftwareRenderer.h"

unique_ptr<IKeyManager> _keyManager;
unique_ptr<IMouseManager> _mouseManager;
unique_ptr<IAudioInputDevice> _audioInputDevice;
unique_ptr<Emulator> _emu(new Emulator());
bool _softwareRenderer = false;

static void* _windowHandle = nullptr;
static void* _viewerHandle = nullptr;

static constexpr const char* _buildDateTime = __DATE__ ", " __TIME__;

static InteropNotificationListeners _listeners;

struct InteropRomInfo
{
	char RomPath[2000];
	char PatchPath[2000];
	RomFormat Format;
	ConsoleType Console;
	DipSwitchInfo DipSwitches;
	CpuType CpuTypes[5];
	uint32_t CpuTypeCount;
};

IRenderingDevice* InitRenderer()
{
	if(_softwareRenderer) {
		return new SoftwareRenderer(_emu.get());
	} else {
#ifdef _WIN32
		return new Renderer(_emu.get(), (HWND)_viewerHandle);
#elif __APPLE__
		return new SoftwareRenderer(_emu.get());
#else
		return new LinuxOglRenderer(_emu.get(), _viewerHandle);
#endif
	}
}

IAudioDevice* InitSoundManager()
{
#ifdef _WIN32
	return SoundManager::Create(_emu.get(), (HWND)_windowHandle);
#else
	return SdlSoundManager::Create(_emu.get());
#endif
}

extern "C"
{
	DllExport bool __stdcall TestDll()
	{
		return true;
	}

	DllExport uint32_t __stdcall GetMesenVersion()
	{
		return _emu->GetSettings()->GetVersion();
	}

	DllExport const char* __stdcall GetMesenBuildDate()
	{
		return _buildDateTime;
	}

	DllExport void __stdcall InitDll()
	{
		_emu->Initialize();
		KeyManager::SetSettings(_emu->GetSettings());
	}

	DllExport void __stdcall InitializeEmu(const char* homeFolder, void* windowHandle, void* viewerHandle, bool softwareRenderer, bool noAudio, bool noVideo, bool noInput)
	{
		FolderUtilities::SetHomeFolder(homeFolder);

		if(windowHandle != nullptr && viewerHandle != nullptr) {
			_windowHandle = windowHandle;
			_viewerHandle = viewerHandle;
			_softwareRenderer = softwareRenderer;

			_emu->SetAudioVideoInitCallback(noVideo ? nullptr : InitSoundManager, noAudio ? nullptr : InitRenderer);

			//The PC's microphone or line-in, for the machines that listen to one (opened only while one does)
#ifdef _WIN32
			_audioInputDevice.reset(new WasapiCapture(_emu->GetAudioInput()));
			_emu->GetAudioInput()->SetDevice(_audioInputDevice.get());
#endif

			if(!noInput) {
#ifdef _WIN32
				_keyManager.reset(new WindowsKeyManager(_emu.get(), (HWND)_windowHandle));
				_mouseManager.reset(new WindowsMouseManager());
#elif __APPLE__
				_keyManager.reset(new MacOSKeyManager(_emu.get()));
				_mouseManager.reset(new MacOSMouseManager());
#else
				_keyManager.reset(new LinuxKeyManager(_emu.get()));
				_mouseManager.reset(new LinuxMouseManager(_windowHandle));
#endif

				KeyManager::RegisterKeyManager(_keyManager.get());
			}
		}
	}

	DllExport void __stdcall SetFullscreenMode(FullscreenSettings settings)
	{
		shared_ptr<IRenderingDevice> renderer = _emu->GetRenderer();
		if(renderer) {
			renderer->SetFullscreenMode(settings);
		}
	}

	DllExport bool __stdcall LoadRom(char* filename, char* patchFile)
	{
		_emu->GetGameClient()->Disconnect();
		return _emu->LoadRom((VirtualFile)filename, patchFile ? (VirtualFile)patchFile : VirtualFile());
	}

	DllExport void __stdcall AddKnownGameFolder(char* folder)
	{
		FolderUtilities::AddKnownGameFolder(folder);
	}

	DllExport void __stdcall GetRomInfo(InteropRomInfo& info)
	{
		RomInfo romInfo = _emu->GetRomInfo();

		string romPath = romInfo.RomFile;
		string patchPath = romInfo.PatchFile;

		memset(info.RomPath, 0, sizeof(info.RomPath));
		memset(info.PatchPath, 0, sizeof(info.PatchPath));

		memcpy(info.RomPath, romPath.c_str(), romPath.size());
		memcpy(info.PatchPath, patchPath.c_str(), patchPath.size());
		info.Format = romInfo.Format;
		info.Console = _emu->GetConsoleType();
		info.DipSwitches = romInfo.DipSwitches;

		vector<CpuType> cpuTypes = _emu->GetCpuTypes();
		info.CpuTypeCount = std::min<uint32_t>((uint32_t)cpuTypes.size(), 5);
		for(size_t i = 0; i < 5 && i < cpuTypes.size(); i++) {
			info.CpuTypes[i] = cpuTypes[i];
		}
	}

	DllExport TimingInfo __stdcall GetTimingInfo(CpuType cpuType)
	{
		return _emu->GetTimingInfo(cpuType);
	}

	DllExport void __stdcall TakeScreenshot()
	{
		//On a machine that boots its software from a disk the BIOS's name alone says nothing about
		//what is on screen, so the file is named after both, as the window title and recordings are.
		//The screenshot code drops the name's extension, so one is added for it to drop - a dot in
		//the disk's own name survives.
		string name;
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			string disk = nes->GetInsertedDiskPath();
			if(!disk.empty()) {
				name = FolderUtilities::GetFilename(_emu->GetRomInfo().RomFile.GetFileName(), false) + " - " +
					FolderUtilities::GetFilename(disk, false) + ".png";
			}
		}
		_emu->GetVideoDecoder()->TakeScreenshot(name);
	}

	DllExport void __stdcall ProcessAudioPlayerAction(AudioPlayerActionParams p)
	{
		_emu->ProcessAudioPlayerAction(p);
	}

	DllExport void __stdcall GetArchiveRomList(char* filename, char* outBuffer, uint32_t maxLength)
	{
		std::ostringstream out;
		unique_ptr<ArchiveReader> reader = ArchiveReader::GetReader(filename);
		if(reader) {
			for(string romName : reader->GetFileList(VirtualFile::RomExtensions)) {
				out << romName << "[!|!]";
			}
		}

		StringUtilities::CopyToBuffer(out.str(), outBuffer, maxLength);
	}

	//BBK floppy disk list for the "Select Disk" menu. Format: "<currentIndex>[!|!]<name0>[!|!]<name1>...".
	//Empty output means the running game is not a BBK machine (or no console is loaded).
	DllExport void __stdcall GetNesDiskList(char* outBuffer, uint32_t maxLength)
	{
		std::ostringstream out;
		//The list is built by scanning a folder the user picked, so it meets whatever is in
		//it. Anything thrown here crosses the interop boundary and reaches the UI as the
		//useless "external component has thrown an exception" - an empty list and a line in
		//the log is a far better answer than taking the emulator down.
		try {
			if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
				int32_t currentIndex = -1;
				vector<string> disks = nes->GetBbkDiskList(currentIndex);
				if(!disks.empty()) {
					out << currentIndex << "[!|!]";
					for(string& name : disks) {
						out << name << "[!|!]";
					}
				}
			}
		} catch(std::exception& ex) {
			MessageManager::Log(string("[Disk] Could not list the media folder: ") + ex.what());
			out.str("");
		}

		StringUtilities::CopyToBuffer(out.str(), outBuffer, maxLength);
	}

	//True while a BBK learning machine game/BIOS is running, regardless of how many disk images
	//are available - lets the UI show the disk menu (and its Change Folder option) on an empty folder.
	//Where the video on the mounted disc is, for the UI's "play from the disc" menu. Format:
	//"<lba>,<sectors>,<contentSectors>,<firstItem>,<itemCount>[!|!]..." - see CdSegmentIndex
	//for what one of these is and why the disc's own directory is not what says so.
	DllExport void __stdcall GetNesVideoReels(char* outBuffer, uint32_t maxLength)
	{
		std::ostringstream out;
		//Reading a disc meets whatever is on it, and anything thrown here crosses the interop
		//boundary as the useless "external component has thrown an exception"
		try {
			if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
				for(CdVideoReel& reel : nes->GetVideoReels()) {
					out << reel.Lba << "," << reel.Sectors << "," << reel.ContentSectors << ","
						<< reel.FirstItem << "," << reel.ItemCount << "[!|!]";
				}
			}
		} catch(std::exception& ex) {
			MessageManager::Log(string("[Video CD] Could not read the disc's items: ") + ex.what());
			out.str("");
		}

		StringUtilities::CopyToBuffer(out.str(), outBuffer, maxLength);
	}

	//The file in the running machine's drive, for the window title. Empty when the drive is
	//empty or the machine has none.
	DllExport void __stdcall GetNesInsertedDiskPath(char* outBuffer, uint32_t maxLength)
	{
		string path;
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			path = nes->GetInsertedDiskPath();
		}
		StringUtilities::CopyToBuffer(path, outBuffer, maxLength);
	}

	//The path of the disc the running machine has mounted, so the UI can offer its video
	//tracks to an external player. Empty when there is no disc, or no drive to hold one.
	DllExport void __stdcall GetNesVideoDiscPath(char* outBuffer, uint32_t maxLength)
	{
		string path;
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			path = nes->GetVideoDiscPath();
		}
		StringUtilities::CopyToBuffer(path, outBuffer, maxLength);
	}

	//The video the machine is waiting on, if it has asked for one. Returns true once per
	//request; the caller then owns it and must call NesVideoPlaybackEnded, because the
	//machine's own program is stopped until it does. Only for the external player - the core
	//takes the request itself unless that has been chosen, see NesConsole::ClockDiscVideo.
	DllExport bool __stdcall GetNesVideoPlayRequest(uint8_t* track, uint32_t* startMsf, uint32_t* endMsf)
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->TakeVideoPlayRequest(*track, *startMsf, *endMsf);
		}
		return false;
	}

	//"completed" says the video ran to its end rather than being stopped part way, which is
	//what decides whether the transport carries on into the next one
	DllExport void __stdcall NesVideoPlaybackEnded(bool completed)
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			nes->EndVideoPlayback(completed);
		}
	}

	//The transport for a video the core is decoding itself: where it has got to, how long it
	//is, and whether it is paused. False when nothing is playing, which is what hides the
	//controls. Which drive is showing it is the console's business, but the player is not -
	//it is asked for directly rather than growing four more methods on NesConsole.
	DllExport bool __stdcall GetNesDiscVideoStatus(bool* paused, double* position, double* duration)
	{
		NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get());
		CdVideoPlayer* player = nes ? nes->GetDiscVideoPlayer() : nullptr;
		//Only while it is what the screen shows: with the machine's own screen up in front,
		//the window is the machine's again and the transport has nothing to point at
		if(!player || !nes->IsDiscVideoOnScreen()) {
			return false;
		}
		*paused = player->IsPaused();
		*position = player->GetPosition();
		*duration = player->GetDuration();
		return true;
	}

	//The three things the transport can ask for. Each is a request the player picks up on its
	//own thread when it next clocks a frame - none of them touch the decoder from here.
	DllExport void __stdcall SetNesDiscVideoPaused(bool paused)
	{
		NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get());
		if(CdVideoPlayer* player = nes ? nes->GetDiscVideoPlayer() : nullptr) {
			player->SetPaused(paused);
		}
	}

	DllExport void __stdcall SeekNesDiscVideo(double seconds)
	{
		NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get());
		if(CdVideoPlayer* player = nes ? nes->GetDiscVideoPlayer() : nullptr) {
			player->RequestSeek(seconds);
		}
	}

	//Ends this video now. The machine is told the video finished, so it carries on as if it
	//had played to the end - the same answer it gets when a video runs out.
	DllExport void __stdcall SkipNesDiscVideo()
	{
		NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get());
		if(CdVideoPlayer* player = nes ? nes->GetDiscVideoPlayer() : nullptr) {
			player->RequestSkip();
		}
	}

	DllExport bool __stdcall IsNesBbkGame()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->IsBbkGame();
		}
		return false;
	}

	//The 八通 BT-686, whose main board the Game menu offers
	DllExport bool __stdcall IsNesBt686()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->IsBt686();
		}
		return false;
	}

	//Its main board - see NesConsole::GetBt686Board
	DllExport int32_t __stdcall GetNesBt686Board()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->GetBt686Board();
		}
		return -1;
	}

	//The card slots of the BT-686 or the PEC-9388 for the Game menu - see CardSlotSet::Menu -
	//"[!|!]" between lines; empty for any other machine
	DllExport void __stdcall GetNesCardSlots(char* outBuffer, uint32_t maxLength)
	{
		std::ostringstream out;
		//The list comes from scanning the rom's folder, which meets whatever is in it
		try {
			if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
				if(ICardSlotMachine* machine = dynamic_cast<ICardSlotMachine*>(nes->GetMapper())) {
					for(string& line : machine->GetSlotMenu()) {
						out << line << "[!|!]";
					}
				}
			}
		} catch(std::exception& ex) {
			MessageManager::Log(string("[Cards] Could not list the cards: ") + ex.what());
			out.str("");
		}
		StringUtilities::CopyToBuffer(out.str(), outBuffer, maxLength);
	}

	DllExport void __stdcall SetNesCardSlot(int32_t slot, int32_t choice)
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			if(ICardSlotMachine* machine = dynamic_cast<ICardSlotMachine*>(nes->GetMapper())) {
				machine->ChooseSlot(slot, choice);
			}
		}
	}

	//For the test runner, before the rom loads: "empty", "ram", a card's file, or "" to keep the file's own
	DllExport void __stdcall PresetNesCardSlots(char* romPath, char* slot2, char* slot3)
	{
		CardSlots::Preset(romPath, slot2, slot3);
	}

	DllExport bool __stdcall IsNesTapeCard()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->IsTapeCard();
		}
		return false;
	}

	//The running cassette card: 0 for none, 1 for the PLQ card, 2 for the QLS one, 3 for the
	//YuXing game card, 4 for a machine with a cassette input of its own (see TapeDeck)
	DllExport int32_t __stdcall GetNesTapeCardKind()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			return nes->GetTapeCardKind();
		}
		return 0;
	}

	//Which cassette card a tape is for, from its recording (same numbering; 0 = can't tell)
	DllExport int32_t __stdcall ChooseNesTapeCardKind(char* path)
	{
		return NesConsole::ChooseTapeCardKind(path ? path : "");
	}

	//Plays the PC's sound input (microphone or line-in) into the running cassette card's player, as
	//a cassette deck plugged into it would: the right channel to the card, the left to the speaker
	DllExport void __stdcall InsertNesTapeFromAudioInput()
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			nes->InsertTape(AudioTape::LiveInputPath);
		}
	}

	//Puts a tape in the running cassette card's player and starts it
	DllExport void __stdcall InsertNesTape(char* path)
	{
		if(NesConsole* nes = dynamic_cast<NesConsole*>(_emu->GetConsole().get())) {
			nes->InsertTape(path ? path : "");
		}
	}

	//Queue a specific floppy image to mount on the next boot of a learning machine (used when a
	//.img is opened directly from the UI, which then loads that machine's BIOS ROM). The slot
	//lives on the shared floppy controller: no mapper - and so no machine - exists yet here.
	DllExport void __stdcall SetBbkBootDisk(char* path)
	{
		BbkFdc::SetPendingBootDisk(path ? path : "");
	}

	//A page the YuXing host's browser asked for (YuxingWebRequest), from the UI's own thread
	DllExport void __stdcall YuxingWebResponse(uint32_t id, uint8_t* data, uint32_t length)
	{
		YuxingWebBridge::Respond(id, data, length);
	}

	//The data file's texts for the YuXing host, and the built-in ones to write it from
	DllExport void __stdcall YuxingServerSetData(uint8_t* data, uint32_t length)
	{
		YuxingServerData::Set(data, length);
	}

	DllExport uint32_t __stdcall YuxingServerGetDefaults(uint8_t* buffer, uint32_t size)
	{
		return YuxingServerData::GetDefaults(buffer, size);
	}

	DllExport bool __stdcall IsRunning()
	{
		return _emu->IsRunning();
	}

	DllExport int32_t __stdcall GetStopCode()
	{
		return _emu->GetStopCode();
	}

	DllExport void __stdcall Stop()
	{
		_emu->GetGameClient()->Disconnect();
		_emu->Stop(true);
	}

	DllExport void __stdcall Pause()
	{
		if(!_emu->GetGameClient()->Connected()) {
			_emu->Pause();
		}
	}

	DllExport void __stdcall Resume()
	{
		if(!_emu->GetGameClient()->Connected()) {
			_emu->Resume();
		}
	}

	DllExport bool __stdcall IsPaused()
	{
		return _emu->IsPaused();
	}

	DllExport void __stdcall Release()
	{
		if(_emu) {
			_emu->Stop(true);
			_emu->Release();
			_emu->GetAudioInput()->SetDevice(nullptr);
		}
		_audioInputDevice.reset();

		_keyManager.reset();
		_emu.reset();
	}

	DllExport INotificationListener* __stdcall RegisterNotificationCallback(NotificationListenerCallback callback)
	{
		return _listeners.RegisterNotificationCallback(callback, _emu.get());
	}

	DllExport void __stdcall UnregisterNotificationCallback(INotificationListener* listener)
	{
		_listeners.UnregisterNotificationCallback(listener);
	}

	DllExport void __stdcall DisplayMessage(char* title, char* message, char* param1)
	{
		MessageManager::DisplayMessage(title, message, param1 ? param1 : "");
	}

	DllExport void __stdcall GetLog(char* outBuffer, uint32_t maxLength)
	{
		StringUtilities::CopyToBuffer(MessageManager::GetLog(), outBuffer, maxLength);
	}

	DllExport void __stdcall SetRendererSize(uint32_t width, uint32_t height)
	{
		if(_emu->GetVideoRenderer()) {
			_emu->GetVideoRenderer()->SetRendererSize(width, height);
		}
	}

	DllExport double __stdcall GetAspectRatio()
	{
		return _emu->GetSettings()->GetAspectRatio(_emu->GetRegion(), _emu->GetVideoDecoder()->GetBaseFrameInfo(true));
	}

	DllExport FrameInfo __stdcall GetBaseScreenSize()
	{
		if(_emu->GetVideoDecoder()) {
			return _emu->GetVideoDecoder()->GetBaseFrameInfo(true);
		}
		return { 256, 240 };
	}

	DllExport uint32_t __stdcall GetGameMemorySize(MemoryType type)
	{
		return _emu->GetMemory(type).Size;
	}

	DllExport void __stdcall ClearCheats()
	{
		_emu->GetCheatManager()->ClearCheats();
	}

	DllExport void __stdcall SetCheats(CheatCode codes[], uint32_t length)
	{
		_emu->GetCheatManager()->SetCheats(codes, length);
	}

	DllExport bool __stdcall GetConvertedCheat(CheatCode input, InternalCheatCode& output)
	{
		return _emu->GetCheatManager()->GetConvertedCheat(input, output);
	}

	DllExport void __stdcall GetRomHash(HashType hashType, char* outBuffer, uint32_t maxLength)
	{
		StringUtilities::CopyToBuffer(_emu->GetHash(hashType), outBuffer, maxLength);
	}

	DllExport void __stdcall InputBarcode(uint64_t barcode, uint32_t digitCount)
	{
		_emu->InputBarcode(barcode, digitCount);
	}

	DllExport void __stdcall ProcessTapeRecorderAction(TapeRecorderAction action, char* filename)
	{
		_emu->ProcessTapeRecorderAction(action, filename);
	}

	DllExport void __stdcall ExecuteShortcut(ExecuteShortcutParams params)
	{
		_emu->GetNotificationManager()->SendNotification(ConsoleNotificationType::ExecuteShortcut, &params);
	}

	DllExport bool __stdcall IsShortcutAllowed(EmulatorShortcut shortcut, uint32_t shortcutParam)
	{
		return _emu->GetShortcutKeyHandler()->IsShortcutAllowed(shortcut, shortcutParam);
	}

	DllExport void __stdcall WriteLogEntry(char* message)
	{
		MessageManager::Log(message);
	}

	DllExport void __stdcall SaveState(uint32_t stateIndex)
	{
		_emu->GetSaveStateManager()->SaveState(stateIndex);
	}

	DllExport void __stdcall LoadState(uint32_t stateIndex)
	{
		_emu->GetSaveStateManager()->LoadState(stateIndex);
	}
	DllExport void __stdcall SaveStateFile(char* filepath)
	{
		_emu->GetSaveStateManager()->SaveState(filepath);
	}

	DllExport void __stdcall LoadStateFile(char* filepath)
	{
		_emu->GetSaveStateManager()->LoadState(filepath);
	}

	DllExport void __stdcall LoadRecentGame(char* filepath, bool resetGame)
	{
		_emu->GetSaveStateManager()->LoadRecentGame(filepath, resetGame);
	}

	DllExport int32_t __stdcall GetSaveStatePreview(char* saveStatePath, uint8_t* pngData)
	{
		return _emu->GetSaveStateManager()->GetSaveStatePreview(saveStatePath, pngData);
	}

	class PgoKeyManager : public IKeyManager
	{
	public:
		void RefreshState() {}
		void UpdateDevices() {}
		bool IsMouseButtonPressed(MouseButton button) { return false; }
		bool IsKeyPressed(uint16_t keyCode) { return keyCode == 10 && (_emu->GetFrameCount() % 7) <= 3; }

		vector<uint16_t> GetPressedKeys() { return {}; }
		string GetKeyName(uint16_t keyCode) { return ""; }
		uint16_t GetKeyCode(string keyName) { return 0; }

		bool SetKeyState(uint16_t scanCode, bool state) { return false; }
		void ResetKeyState() {}
		void SetDisabled(bool disabled) {}
	};

	DllExport void __stdcall PgoRunTest(vector<string> testRoms, bool enableDebugger)
	{
		FolderUtilities::SetHomeFolder("../PGOMesenHome");
		PgoKeyManager pgoKeyManager;
		KeyManager::RegisterKeyManager(&pgoKeyManager);

		for(size_t i = 0; i < testRoms.size(); i++) {
			std::cout << "Running: " << testRoms[i] << std::endl;

			KeyManager::SetSettings(_emu->GetSettings());
			_emu->Initialize();

			//Map key #10 to the start button for all consoles - this key is toggled on/off every 4 frames
			NesConfig& nesCfg = _emu->GetSettings()->GetNesConfig();
			nesCfg.Port1.Type = ControllerType::NesController;
			nesCfg.Port1.Keys.Mapping1.Start = 10;

			SnesConfig& snesCfg = _emu->GetSettings()->GetSnesConfig();
			snesCfg.Port1.Type = ControllerType::SnesController;
			snesCfg.Port1.Keys.Mapping1.Start = 10;

			GameboyConfig& gbCfg = _emu->GetSettings()->GetGameboyConfig();
			gbCfg.Model = GameboyModel::GameboyColor;
			gbCfg.Controller.Keys.Mapping1.Start = 10;

			PcEngineConfig& pceCfg = _emu->GetSettings()->GetPcEngineConfig();
			pceCfg.Port1.Type = ControllerType::PceController;
			pceCfg.Port1.Keys.Mapping1.Start = 10;

			_emu->GetSettings()->SetFlag(EmulationFlags::MaximumSpeed);
			_emu->LoadRom((VirtualFile)testRoms[i], VirtualFile());

			if(enableDebugger) {
				//turn on debugger to profile the debugger's code too
				_emu->GetDebugger(true);
			}

			std::this_thread::sleep_for(std::chrono::duration<int, std::milli>(5000));
			std::cout << "Ran for " << _emu->GetFrameCount() << " frames" << std::endl;

			_emu->Stop(false);
			_emu->Release();
		}
	}
}