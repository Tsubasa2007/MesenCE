using Avalonia.Media.Imaging;
using Mesen.Config.Shortcuts;
using Mesen.Localization;
using Mesen.Utilities;
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

namespace Mesen.Interop
{
	public class EmuApi
	{
		public const string DllName = "MesenCore.dll";
		private const string DllPath = EmuApi.DllName;

		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool TestDll();
		[DllImport(DllPath)] public static extern void InitDll();

		[DllImport(DllPath, EntryPoint = "GetMesenVersion")] private static extern UInt32 GetMesenVersionWrapper();
		public static Version GetMesenVersion()
		{
			UInt32 version = GetMesenVersionWrapper();
			UInt32 revision = version & 0xFF;
			UInt32 minor = (version >> 8) & 0xFF;
			UInt32 major = (version >> 16) & 0xFFFF;
			return new Version((int)major, (int)minor, (int)revision);
		}

		[DllImport(DllPath, EntryPoint = "GetMesenBuildDate")] private static extern IntPtr GetMesenBuildDateWrapper();
		public static string GetMesenBuildDate()
		{
			return Utf8Utilities.PtrToStringUtf8(GetMesenBuildDateWrapper());
		}

		[DllImport(DllPath)] public static extern IntPtr RegisterNotificationCallback(NotificationListener.NotificationCallback callback);
		[DllImport(DllPath)] public static extern void UnregisterNotificationCallback(IntPtr notificationListener);

		[DllImport(DllPath)] public static extern void InitializeEmu([MarshalAs(UnmanagedType.LPUTF8Str)] string homeFolder, IntPtr windowHandle, IntPtr dxViewerHandle, [MarshalAs(UnmanagedType.I1)] bool useSoftwareRenderer, [MarshalAs(UnmanagedType.I1)] bool noAudio, [MarshalAs(UnmanagedType.I1)] bool noVideo, [MarshalAs(UnmanagedType.I1)] bool noInput);

		[DllImport(DllPath)] public static extern void Release();

		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsRunning();
		[DllImport(DllPath)] public static extern void Stop();
		[DllImport(DllPath)] public static extern Int32 GetStopCode();

		[DllImport(DllPath)] public static extern void Pause();
		[DllImport(DllPath)] public static extern void Resume();
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsPaused();

		[DllImport(DllPath)] public static extern void TakeScreenshot();

		[DllImport(DllPath)] public static extern void ProcessAudioPlayerAction(AudioPlayerActionParams p);

		[DllImport(DllPath)]
		[return: MarshalAs(UnmanagedType.I1)]
		public static extern bool LoadRom(
			[MarshalAs(UnmanagedType.LPUTF8Str)] string filepath,
			[MarshalAs(UnmanagedType.LPUTF8Str)] string? patchFile = null
		);

		[DllImport(DllPath, EntryPoint = "GetRomInfo")] private static extern void GetRomInfoWrapper(out InteropRomInfo romInfo);
		public static RomInfo GetRomInfo()
		{
			InteropRomInfo info;
			EmuApi.GetRomInfoWrapper(out info);
			return new RomInfo(info);
		}

		[DllImport(DllPath)] public static extern void LoadRecentGame([MarshalAs(UnmanagedType.LPUTF8Str)] string filepath, [MarshalAs(UnmanagedType.I1)] bool resetGame);

		[DllImport(DllPath)] public static extern void AddKnownGameFolder([MarshalAs(UnmanagedType.LPUTF8Str)] string folder);

		[DllImport(DllPath)] public static extern void SetFullscreenMode(FullscreenSettings settings);

		[DllImport(DllPath)] public static extern TimingInfo GetTimingInfo(CpuType cpuType);

		[DllImport(DllPath)] public static extern double GetAspectRatio();
		[DllImport(DllPath)] public static extern FrameInfo GetBaseScreenSize();
		[DllImport(DllPath)] public static extern Int32 GetGameMemorySize(MemoryType type);

		[DllImport(DllPath)] public static extern void SetRendererSize(UInt32 width, UInt32 height);

		[DllImport(DllPath)] public static extern void ExecuteShortcut(ExecuteShortcutParams p);
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsShortcutAllowed(EmulatorShortcut shortcut, UInt32 shortcutParam = 0);

		[DllImport(DllPath, EntryPoint = "GetLog")] private static extern void GetLogWrapper(IntPtr outLog, Int32 maxLength);
		public static string GetLog() { return Utf8Utilities.CallStringApi(GetLogWrapper, 100000); }

		[DllImport(DllPath)] public static extern void WriteLogEntry([MarshalAs(UnmanagedType.LPUTF8Str)] string message);
		[DllImport(DllPath)] public static extern void DisplayMessage([MarshalAs(UnmanagedType.LPUTF8Str)] string title, [MarshalAs(UnmanagedType.LPUTF8Str)] string message, [MarshalAs(UnmanagedType.LPUTF8Str)] string? param1 = null);

		[DllImport(DllPath, EntryPoint = "GetRomHash")] private static extern void GetRomHashWrapper(HashType hashType, IntPtr outLog, Int32 maxLength);
		public static string GetRomHash(HashType hashType)
		{
			return Utf8Utilities.CallStringApi((IntPtr outLog, Int32 maxLength) => {
				GetRomHashWrapper(hashType, outLog, maxLength);
			}, 1000000);
		}

		[DllImport(DllPath)] public static extern IntPtr GetArchiveRomList([MarshalAs(UnmanagedType.LPUTF8Str)] string filename, IntPtr outFileList, Int32 maxLength);

		//True while a BBK game/BIOS is running (independent of how many disk images exist).
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsNesBbkGame();
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsNesBt686();
		//-1 when not a BT-686; bit 0 = the older board (Earlier), bit 1 = set by the opened built-in
		//ROM, not the setting
		[DllImport(DllPath)] public static extern int GetNesBt686Board();

		//Queue a .img/.ima to mount on the next BBK boot (call before loading the BBK BIOS ROM).
		[DllImport(DllPath)] public static extern void SetBbkBootDisk([MarshalAs(UnmanagedType.LPUTF8Str)] string path);

		//The page a YuxingWebRequest notification asked for (see YuxingWebService)
		[DllImport(DllPath)] public static extern void YuxingWebResponse(UInt32 id, byte[] data, UInt32 length);
		//The YuXing host's texts (see YuxingServerFile)
		[DllImport(DllPath)] public static extern void YuxingServerSetData(byte[]? data, UInt32 length);
		[DllImport(DllPath)] public static extern UInt32 YuxingServerGetDefaults(byte[]? buffer, UInt32 size);

		//True while one of the audio-visual cassette cards is running
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool IsNesTapeCard();
		[DllImport(DllPath)] public static extern void InsertNesTape([MarshalAs(UnmanagedType.LPUTF8Str)] string path);
		[DllImport(DllPath)] public static extern void InsertNesTapeFromAudioInput();
		//0 = no cassette card / can't tell, 1 = the 普里奇 card, 2 = the 奇老师 card
		[DllImport(DllPath)] public static extern int GetNesTapeCardKind();
		[DllImport(DllPath)] public static extern int ChooseNesTapeCardKind([MarshalAs(UnmanagedType.LPUTF8Str)] string path);

		[DllImport(DllPath, EntryPoint = "GetNesVideoDiscPath")] private static extern void GetNesVideoDiscPathWrapper(IntPtr outPath, Int32 maxLength);
		//The disc the running machine has mounted, or an empty string when it has none.
		public static string GetNesVideoDiscPath()
		{
			return Utf8Utilities.CallStringApi((IntPtr outPath, Int32 maxLength) => {
				GetNesVideoDiscPathWrapper(outPath, maxLength);
			}, 2000);
		}

		[DllImport(DllPath, EntryPoint = "GetNesInsertedDiskPath")] private static extern void GetNesInsertedDiskPathWrapper(IntPtr outPath, Int32 maxLength);
		//The floppy or disc in the running machine's drive, or an empty string when it has none.
		public static string GetNesInsertedDiskPath()
		{
			return Utf8Utilities.CallStringApi((IntPtr outPath, Int32 maxLength) => {
				GetNesInsertedDiskPathWrapper(outPath, maxLength);
			}, 2000);
		}

		[DllImport(DllPath, EntryPoint = "GetNesVideoReels")] private static extern void GetNesVideoReelsWrapper(IntPtr outList, Int32 maxLength);
		//Where the video on the mounted disc is. These discs keep nearly all of it as segment
		//items rather than as tracks, and only the core knows how those are addressed - see
		//CdSegmentIndex. Empty when there is no disc, or nothing on it that plays.
		public static List<VideoCdReel> GetNesVideoReels()
		{
			string raw = Utf8Utilities.CallStringApi((IntPtr outList, Int32 maxLength) => {
				GetNesVideoReelsWrapper(outList, maxLength);
			}, 100000);

			List<VideoCdReel> reels = new();
			foreach(string entry in raw.Split(new string[] { "[!|!]" }, StringSplitOptions.RemoveEmptyEntries)) {
				string[] parts = entry.Split(',');
				if(parts.Length == 5 &&
					uint.TryParse(parts[0], out uint lba) && uint.TryParse(parts[1], out uint sectors) &&
					uint.TryParse(parts[2], out uint content) && uint.TryParse(parts[3], out uint first) &&
					uint.TryParse(parts[4], out uint count)) {
					reels.Add(new VideoCdReel(lba, sectors, content, first, count));
				}
			}
			return reels;
		}

		//The video the running machine has asked to play, if any. True once per request - the
		//machine's program is stopped until NesVideoPlaybackEnded() answers it. Only for the
		//external player: the core takes the request itself unless that has been chosen.
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetNesVideoPlayRequest(out byte track, out UInt32 startMsf, out UInt32 endMsf);
		[DllImport(DllPath)] public static extern void NesVideoPlaybackEnded([MarshalAs(UnmanagedType.I1)] bool completed);

		//How long an item on the mounted disc is: discSeconds is how long it plays for,
		//streamSeconds is the span its own clocks cover - near zero for a single still
		//picture. Reads the mounted image, so only from the emulation thread.
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetNesDiscItemSeconds(UInt32 lba, UInt32 sectors, out double discSeconds, out double streamSeconds);

		//Where one of the mounted disc's videos is. The number is the one a title names.
		//Reads the mounted image, so only from the emulation thread.
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetNesDiscTrackExtent(UInt32 video, out UInt32 lba, out UInt32 sectors);

		//Write one of a disc's items out as an MPEG-1 file - see CdStreamFile. from and to are
		//counted in the sectors that carry the stream, to of 0 meaning the rest of the item.
		//Reads the named image itself, so this may be called from any thread and from a disc
		//that is not mounted. Returns how many sectors were written.
		[DllImport(DllPath)] public static extern UInt32 ExtractNesDiscItem([MarshalAs(UnmanagedType.LPUTF8Str)] string binPath, UInt32 lba, UInt32 sectors, UInt32 from, UInt32 to, [MarshalAs(UnmanagedType.I1)] bool retime, [MarshalAs(UnmanagedType.LPUTF8Str)] string outPath);

		//The pack clock at a sector of a named image, or at the nearest one either side of it.
		//Reads the named image itself, so this too may be called from any thread.
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetNesDiscPackClock([MarshalAs(UnmanagedType.LPUTF8Str)] string binPath, UInt32 lba, [MarshalAs(UnmanagedType.I1)] bool searchBack, out double clock);

		//The transport for a video the core is showing itself. False when none is on screen,
		//which is what hides the controls.
		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetNesDiscVideoStatus([MarshalAs(UnmanagedType.I1)] out bool paused, out double position, out double duration);
		[DllImport(DllPath)] public static extern void SetNesDiscVideoPaused([MarshalAs(UnmanagedType.I1)] bool paused);
		[DllImport(DllPath)] public static extern void SeekNesDiscVideo(double seconds);
		[DllImport(DllPath)] public static extern void SkipNesDiscVideo();

		[DllImport(DllPath, EntryPoint = "GetNesDiskList")] private static extern void GetNesDiskListWrapper(IntPtr outList, Int32 maxLength);
		//Returns the swappable BBK floppy disk names and the index of the inserted disk (-1 if none).
		//The list is empty for non-BBK games.
		public static (int CurrentIndex, List<string> Disks) GetNesDiskList()
		{
			string raw = Utf8Utilities.CallStringApi((IntPtr outList, Int32 maxLength) => {
				GetNesDiskListWrapper(outList, maxLength);
			}, 100000);

			int currentIndex = -1;
			List<string> disks = new List<string>();
			if(raw.Length > 0) {
				string[] parts = raw.Split(new string[] { "[!|!]" }, StringSplitOptions.RemoveEmptyEntries);
				if(parts.Length > 0) {
					int.TryParse(parts[0], out currentIndex);
					for(int i = 1; i < parts.Length; i++) {
						disks.Add(parts[i]);
					}
				}
			}
			return (currentIndex, disks);
		}

		[DllImport(DllPath, EntryPoint = "GetNesCardSlots")] private static extern void GetNesCardSlotsWrapper(IntPtr outList, Int32 maxLength);
		//The two card slots (2 and 3) of the BT-686, PEC-9388 or PEC-9588, now and after the next reset, and the
		//cards in the rom's folder. Machine is empty for any other machine.
		public static CardSlotInfo GetNesCardSlots()
		{
			string raw = Utf8Utilities.CallStringApi((IntPtr outList, Int32 maxLength) => {
				GetNesCardSlotsWrapper(outList, maxLength);
			}, 100000);

			CardSlotInfo info = new();
			string[] parts = raw.Split(new string[] { "[!|!]" }, StringSplitOptions.None);
			if(parts.Length >= 3) {
				info.Machine = parts[0];
				for(int i = 0; i < 2; i++) {
					string[] fields = parts[i + 1].Split('|');
					if(fields.Length >= 4) {
						int.TryParse(fields[0], out int now);
						int.TryParse(fields[2], out int next);
						info.Slots[i] = new CardSlot(now, fields[1], next, fields[3]);
					}
				}
				for(int i = 3; i < parts.Length; i++) {
					if(parts[i].Length > 0) {
						info.Cards.Add(parts[i]);
					}
				}
			}
			return info;
		}
		[DllImport(DllPath)] public static extern void SetNesCardSlot(Int32 slot, Int32 choice);
		[DllImport(DllPath)] public static extern void PresetNesCardSlots([MarshalAs(UnmanagedType.LPUTF8Str)] string romPath, [MarshalAs(UnmanagedType.LPUTF8Str)] string slot2, [MarshalAs(UnmanagedType.LPUTF8Str)] string slot3);

		[DllImport(DllPath)] public static extern void SaveState(UInt32 stateIndex);
		[DllImport(DllPath)] public static extern void LoadState(UInt32 stateIndex);
		[DllImport(DllPath)] public static extern void SaveStateFile([MarshalAs(UnmanagedType.LPUTF8Str)] string filepath);
		[DllImport(DllPath)] public static extern void LoadStateFile([MarshalAs(UnmanagedType.LPUTF8Str)] string filepath);

		[DllImport(DllPath, EntryPoint = "GetSaveStatePreview")] private static extern Int32 GetSaveStatePreviewWrapper([MarshalAs(UnmanagedType.LPUTF8Str)] string saveStatePath, [Out] byte[] imgData);
		public static Bitmap? GetSaveStatePreview(string saveStatePath)
		{
			if(File.Exists(saveStatePath)) {
				byte[] buffer = new byte[512 * 478 * 4];
				Int32 size = EmuApi.GetSaveStatePreviewWrapper(saveStatePath, buffer);
				if(size > 0) {
					Array.Resize(ref buffer, size);
					using(MemoryStream stream = new MemoryStream(buffer)) {
						return new Bitmap(stream);
					}
				}
			}
			return null;
		}

		[DllImport(DllPath)][return: MarshalAs(UnmanagedType.I1)] public static extern bool GetConvertedCheat([In] InteropCheatCode input, ref InteropInternalCheatCode output);
		[DllImport(DllPath)] public static extern void SetCheats([In] InteropCheatCode[] cheats, UInt32 cheatCount);
		[DllImport(DllPath)] public static extern void ClearCheats();

		[DllImport(DllPath)] public static extern void InputBarcode(UInt64 barcode, UInt32 digitCount);
		[DllImport(DllPath)] public static extern void ProcessTapeRecorderAction(TapeRecorderAction action, [MarshalAs(UnmanagedType.LPUTF8Str)] string filename = "");
	}

	public struct TimingInfo
	{
		public double Fps;
		public UInt64 MasterClock;
		public UInt32 MasterClockRate;
		public UInt32 FrameCount;

		public UInt32 ScanlineCount;
		public Int32 FirstScanline;
		public UInt32 CycleCount;
	}

	public struct FrameInfo
	{
		public UInt32 Width;
		public UInt32 Height;
	}

	public enum RomFormat
	{
		Unknown,

		Sfc,
		Spc,

		Gb,
		Gbs,

		iNes,
		Unif,
		Fds,
		VsSystem,
		VsDualSystem,
		Nsf,
		StudyBox,

		Pce,
		PceCdRom,
		PceHes,

		Sms,
		GameGear,
		Sg,
		ColecoVision,

		Gba,

		Ws,

		SuperAcan
	}

	public enum ConsoleType
	{
		Snes = 0,
		Gameboy = 1,
		Nes = 2,
		PcEngine = 3,
		Sms = 4,
		Gba = 5,
		Ws = 6,
		SuperAcan = 7,
	}

	public enum ByteCodeFormat
	{
		Bytes,
		HexValue
	}

	public struct InteropDipSwitchInfo
	{
		public UInt32 DatabaseId;
		public UInt32 DipSwitchCount;
	}

	public struct InteropRomInfo
	{
		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 2000)]
		public byte[] RomPath;
		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 2000)]
		public byte[] PatchPath;

		public RomFormat Format;
		public ConsoleType ConsoleType;
		public InteropDipSwitchInfo DipSwitches;

		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 5)]
		public CpuType[] CpuTypes;
		public UInt32 CpuTypeCount;
	}

	public class RomInfo
	{
		public string RomPath = "";
		public string PatchPath = "";
		public RomFormat Format = RomFormat.Unknown;
		public ConsoleType ConsoleType = ConsoleType.Snes;
		public InteropDipSwitchInfo DipSwitches;
		public HashSet<CpuType> CpuTypes = new HashSet<CpuType>();

		public RomInfo() { }

		public RomInfo(InteropRomInfo romInfo)
		{
			RomPath = (ResourcePath)Utf8Utilities.GetStringFromArray(romInfo.RomPath);
			PatchPath = (ResourcePath)Utf8Utilities.GetStringFromArray(romInfo.PatchPath);
			Format = romInfo.Format;
			ConsoleType = romInfo.ConsoleType;
			DipSwitches = romInfo.DipSwitches;

			for(int i = 0; i < romInfo.CpuTypeCount; i++) {
				CpuTypes.Add(romInfo.CpuTypes[i]);
			}
		}

		public string GetRomName()
		{
			return Path.GetFileNameWithoutExtension(((ResourcePath)RomPath).FileName);
		}
	}

	public enum FirmwareType
	{
		DSP1,
		DSP1B,
		DSP2,
		DSP3,
		DSP4,
		ST010,
		ST011,
		ST018,
		Satellaview,
		SufamiTurbo,
		Gameboy,
		GameboyColor,
		GameboyAdvance,
		Sgb1GameboyCpu,
		Sgb2GameboyCpu,
		SGB1,
		SGB2,
		FDS,
		StudyBox,
		PceSuperCd,
		PceGamesExpress,
		ColecoVision,
		WonderSwan,
		WonderSwanColor,
		SwanCrystal,
		Ymf288AdpcmRom,
		SmsBootRom,
		GgBootRom
	}

	//A card slot's content as a menu choice: -2 empty, -1 the RAM card, a card's index in the
	//folder's list, -3 a card from elsewhere
	public record struct CardSlot(int Now, string NowName, int Next, string NextName);

	public class CardSlotInfo
	{
		//"bt686", "pec9388", "pec9588" or empty
		public string Machine = "";
		public CardSlot[] Slots = { new(-2, "", -2, ""), new(-2, "", -2, "") };
		public List<string> Cards = new();
	}

	public struct MissingFirmwareMessage
	{
		public IntPtr Filename;
		public FirmwareType Firmware;
		public UInt32 Size;
		public UInt32 AltSize;
	}

	public struct SufamiTurboFilePromptMessage
	{
		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 5000)]
		public byte[] Filename;
	}

	public struct ExecuteShortcutParams
	{
		public EmulatorShortcut Shortcut;
		public UInt32 Param;
		public IntPtr ParamPtr;
	};

	public enum AudioPlayerAction
	{
		NextTrack,
		PrevTrack,
		SelectTrack,
	}

	public struct AudioPlayerActionParams
	{
		public AudioPlayerAction Action;
		public UInt32 TrackNumber;
	}

	public enum TapeRecorderAction
	{
		Play,
		StartRecord,
		StopRecord
	}

	public enum CheatType : byte
	{
		NesGameGenie = 0,
		NesProActionRocky,
		NesCustom,
		GbGameGenie,
		GbGameShark,
		SnesGameGenie,
		SnesProActionReplay,
		PceRaw,
		PceAddress,
		SmsProActionReplay,
		SmsGameGenie
	}

	public static class CheatTypeExtensions
	{
		public static CpuType ToCpuType(this CheatType cheatType)
		{
			return cheatType switch {
				CheatType.NesGameGenie or CheatType.NesProActionRocky or CheatType.NesCustom => CpuType.Nes,
				CheatType.SnesGameGenie or CheatType.SnesProActionReplay => CpuType.Snes,
				CheatType.GbGameGenie or CheatType.GbGameShark => CpuType.Gameboy,
				CheatType.PceRaw or CheatType.PceAddress => CpuType.Pce,
				CheatType.SmsGameGenie or CheatType.SmsProActionReplay => CpuType.Sms,
				_ => throw new NotImplementedException("unsupported cheat type")
			};
		}
	}

	public struct InteropCheatCode
	{
		public CheatType Type;

		[MarshalAs(UnmanagedType.ByValArray, SizeConst = 16)]
		public byte[] Code;

		public InteropCheatCode(CheatType type, string code)
		{
			Type = type;

			Code = new byte[16];
			byte[] codeBytes = Encoding.UTF8.GetBytes(code);
			Array.Copy(codeBytes, Code, Math.Min(codeBytes.Length, 15));
		}
	}

	public struct InteropInternalCheatCode
	{
		public MemoryType MemType;
		public UInt32 Address;
		public Int16 Compare;
		public byte Value;
		public CheatType Type;
		public CpuType Cpu;
		[MarshalAs(UnmanagedType.I1)] public bool IsRamCode;
		[MarshalAs(UnmanagedType.I1)] public bool IsAbsoluteAddress;
	}

	public enum HashType
	{
		Sha1,
		Sha1Cheat
	}

	public struct SoftwareRendererSurface
	{
		public IntPtr FrameBuffer;
		public UInt32 Width;
		public UInt32 Height;
		[MarshalAs(UnmanagedType.I1)] public bool IsDirty;
	}

	public struct SoftwareRendererFrame
	{
		public SoftwareRendererSurface Frame;
		public SoftwareRendererSurface EmuHud;
		public SoftwareRendererSurface ScriptHud;
	}

	public enum FullscreenMode
	{
		Disabled,
		Borderless,
		Exclusive
	}

	public struct FullscreenSettings
	{
		public IntPtr WindowHandle;
		public UInt32 Width;
		public UInt32 Height;
		public FullscreenMode Mode;
	};
}
