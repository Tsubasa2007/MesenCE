#pragma once
#include "pch.h"
#include "NES/BaseMapper.h"
#include "NES/NesConsole.h"
#include "NES/NesCpu.h"
#include "NES/NesMemoryManager.h"
#include "NES/Mappers/Bbk/PcFdc.h"
#include "NES/Mappers/Bbk/BbkLpcAudio.h"
#include "NES/Mappers/Bbk/BbkPrinter.h"
#include "NES/Mappers/Unlicensed/TapeDeck.h"
#include "NES/NesControlManager.h"
#include "Shared/NotificationManager.h"
#include "Shared/MessageManager.h"
#include "NES/Mappers/CardSlots.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/Serializer.h"
#include "Utilities/CRC32.h"

//八通 BT-686, the 华通 (Huatong) learning machine, with its 系统程序卡 (system program card) in the
//cartridge slot. Read off the card's code; there is no reference emulator for it.
//
//- The machine: a built-in ROM and a card bay of three slots - a long 60-pin one that takes a
//  Famicom cartridge and two short ones, the system card's and SLOT_D, the RAM card's. Each card
//  has its own 74LS273 holding the $4500 page. The built-in ROM holds the reset code, the 16x16
//  font, the speech data and the floppy boot loader; the PPU sees only CHR RAM, 32KB of it.
//- Two main boards, from a tester's real machines (NesConfig::Bt686Board):
//  * the older model (Bt686Board::Earlier): BT686-1 with the BT686-3 card on it, which carries the
//    built-in ROM (512KB, CRC32 B4300B49: an M27C4001, on one of the tester's two machines with
//    its markings removed - "3B32" - and read the same from both), 8KB and 32KB of SRAM and a
//    74LS273. With no card it runs its floppy boot.
//  * the newer model (Bt686Board::Later): a single board with the built-in ROM chip-on-board on a
//    small carrier, "BT040", 1MB: the reset code half (5E8FCE83, read on a real machine by a
//    program from floppy) and a built-in system (7DFD0011: the V3.0 system card's program with
//    its word processor rebuilt), which answers in the system card's slot while latch 10 is clear
//    (BuiltInSystem). Its reset code also sets latches 9 and 10 (below) - 9 set and 10 clear for
//    the cartridge slot, 9 clear and 10 set for the short slots - and with nothing in any slot
//    clears 10 and goes into the system card's slot through its $FFFC: the built-in system starts.
//    The two reset halves differ in that and one more place: the older ROM ends pages 8-10 and
//    12-14 with the interrupt stub and $FFE0 vectors that pages 1-7 have; the newer one has the
//    data that the stub was written over there.
//  The board is the ROM's: opening a built-in ROM's file gives its board, whatever
//  NesConfig::Bt686Board says; for an opened card, that setting picks which built-in ROM to look
//  for, the other one standing in when it is missing.
//- What is opened (see Assemble): the built-in ROM's own file - the machine with both short slots
//  empty - or a card - a system card (512KB) or the 1MB English dictionary card - which goes in
//  slot 2 with the RAM card in slot 3 and the built-in ROM taken from a file of it in the card's
//  folder, the folder above it or Mesen's own (CardSlots::MainRomFolders). An older image with
//  the built-in ROM in front of the card is read the same way. The Game menu then puts any
//  compatible card from that folder, the RAM card or nothing in either short slot, taking effect
//  at the next reset (see ChooseSlot). The PRG the mapper has is the built-in ROM alone; the cards
//  are the slots' own. The cartridge slot is always empty here.
//- $4100-$410F: eight one-bit latches, set by any access - A1-A3 pick the latch, A0 is the value.
//  A second eight, latches 8-15, sit at $4110-$411F, both groups repeating through $4100-$41FF
//  (A5-A7 not looked at). The newer model's reset code uses 9 and 10 (above; 10 clear puts its
//  built-in system in the system card's slot, 9 is not modelled). On the older model latch 11
//  bands the screen as latch 2 does (IsBanded). Shown by the older system cards (V1.0 and the
//  earlier V2.0): their BASIC starts a card in SLOT_D (Alt+F9) from a routine in RAM that switches
//  to the card first and then reads its own table for latches 4 and 5 - reading the card instead.
//  With the English card that is $8D twice, so the writes meant for $4108/$410A go to $4195 and
//  $4197: latches 10 and 11 set. The card never clears 11, and on a tester's older machine its
//  screens come up banded (below) - the top band right and the other three showing CHR RAM never
//  written since power-on - while V2.0 and V3.0, which dropped those writes, and the run-from-RAM
//  menu item are clean. On the newer machine the card starts by itself and this route is not
//  taken, so whether latch 11 bands there is not known; it does not here.
//  Latches 0 and 1 pick what $8000-$FFFF shows, in the 32KB page $4500 selects:
//    1 clear, 0 clear - the built-in mask ROM
//    1 set, 0 clear   - the system card's slot, open bus without one
//    1 clear, 0 set   - SLOT_D: the RAM card, 128KB (HT-DOS's DISKCOPY says "You ram is not
//                       128k" when it is missing, the input method programs refuse to run with
//                       less, and a course disk only runs with exactly that, below) - or a ROM
//                       card put there instead
//    1 set, 0 set     - the 60-pin cartridge slot, empty here
//  Everything powers up clear, so the machine starts in page 0 of the mask ROM. Its reset code
//  clears latches 3-7 and then looks for something to run, three times over: the cartridge slot,
//  the system card's slot and SLOT_D, each taken if its vectors are not $FFFF and (for the last
//  two) $FFFC cannot be written - and with none, the floppy boot in the mask ROM's last page. The
//  order is the machine's, as a real one shows: a cartridge, then the system card, then SLOT_D.
//  A ROM card in either short slot thus starts by itself; with a system card in as well, it is
//  started from the system card (its main menu's run-from-RAM item jumps to SLOT_D).
//  Latch 3 is the mirroring, set = horizontal: the program launcher, finding a YuXing program
//  (one that writes $55xx), copies bit 3 of the value it writes there - the YuXing machines'
//  horizontal mirroring bit. The boot clears it, and the menu, which never sets it, draws its
//  labels in the left name table and a plain screen in the right one: vertical.
//  Latch 2 bands the screen, as the 华通 card for the YuXing machines does (see
//  YuxingMapper::SetHuatongBand): the four bands of eight tile rows each take $1000-$1FFF from
//  their own 4KB of CHR RAM, and which one is shown is the last name table row on the PPU bus -
//  the drawing's own fetches row by row, and software pointing $2006 at $2000, $2100, $2200 or
//  $2300 before it uploads a band's tiles. HT-DOS's console and its programs' full-screen text
//  are drawn this way.
//  Latches 4 and 5 the launcher sets from a code in a loaded program's header ($FFFE/$FFFF, a
//  byte and its complement), comparing the code's two nibbles; both clear without one. With
//  latch 5 set, RAM's $C000-$FFFF stays on the card's last 16KB whatever $4500 says, and only
//  $8000-$BFFF follows it: a course disk's program, loaded into the top of RAM, sets latch 5 and
//  switches $4500 while running from $C000, and keeps calling into the system card with it set
//  - which still pages 32KB at a time. RAM's $8000-$BFFF is the lower half of the 32KB block
//  that $4500 bits 0-1 pick, or its upper half with bit 2 set: the game disks' loader puts a
//  game's 16KB banks at $4500 = 0-6 with latch 5 set, and the last one in the top 16KB, eight
//  banks that fill the card.
//  Latch 4 makes a write to $8000-$FFFF load $4500 with the value written, a cartridge's bank
//  register: the game is started with it set and switches its banks by writing to its own
//  code, as on a cartridge. The launcher rewrites the game's accesses to the YuXing machines'
//  registers into calls to routines of its own that drive these latches, and those set latch 4
//  from bit 5 of a CHR bank write and clear it for a $5500 write with the PRG mode bit clear.
//  What latch 6 switches is not known.
//  Latch 7 is the printer's strobe (below); the BASICs also hold it low for a moment before
//  they first talk to the speech chip.
//- $4200/$4201/$4205 and $4304/$4305: the floppy controller, at the YuXing machines' addresses.
//- $4600: the speech chip - the YuXing machines' LPC decoder and coefficient set. The cards feed it
//  in two ways. V3.0 and the dictionary card send each byte as two writes of $C0 | nibble, the
//  low one first, waiting for bit 7 (ready) before each; a phrase ends with $DF, $DF and $00.
//  V1.0 and V2.0 write whole bytes, each phrase as it is stored - a header ended by $FC (which
//  V3.0 skips), the frames, then 24 bytes of $FF - and at power-on write $FF three times, waiting
//  for ready after each, to see that the chip is there. Unlike the YuXing's, the bytes are not
//  scrambled. The built-in ROM holds the phrases but never drives the chip itself: every card
//  has its own player.
//  The boards differ here (a tester's real machines): the newer one speaks both ways - every
//  system card gives the start-up greeting on it, its own built-in system (half-bytes) too, and
//  the dictionary card talks - while the older one speaks only whole bytes, so V3.0 gives no
//  greeting there and the dictionary card, which runs, is silent. The newer board is taken to tell
//  the two apart by a phrase's first write. The two boards also speak at different speeds, from
//  the pitch of two real machines' start-up phrase: a frame every 20ms on one with an HT-DOS 2.0
//  card, every 25ms on another, taken to have an HT-DOS V1.0 card - that card's age, and the
//  chip's clock being the board's, put that one down as the older board.
//- $4700 and latch 7: the printer. The byte goes out a bit at a time, eight writes to $4700 of
//  the byte shifted left after each (bit 7 is the one taken), and latch 7 pulsed low and high
//  strobes it. Bit 0 of $4017 is the printer's ready line, which the word processor waits for
//  before each byte; nothing here drives it, but with the machine's standard pad in port 2 it
//  reads 1 by then, the keyboard scan having clocked the pad's report out. It prints Epson
//  24-pin bit images (see BbkPrinter), saved as PNG pages.
//- $6000-$7FFF: 8KB of RAM.
//- The keyboard is a Subor keyboard on $4016/$4017 (the card scans it with $04/$06).
//
//Slots (see CardSlots): what a short slot does is the connector's to decide, not the card's - slot
//2 answers with latch 1 set and slot 3 with latch 0 set, whatever is plugged in. So a system card
//in slot 3 is started from there by the reset code and then loses itself, paging "its own" slot
//with latch 1 (a real one does not start that way either), and the RAM card works in slot 2 only
//for software that looks for it there, which none does.
class HuatongBt686 : public BaseMapper, public ICardSlotMachine, public ITapePort
{
private:
	class DiskSwapListener final : public INotificationListener
	{
	private:
		HuatongBt686* _mapper;

	public:
		DiskSwapListener(HuatongBt686* mapper) : _mapper(mapper) {}

		void ProcessNotification(ConsoleNotificationType type, void* parameter) override
		{
			if(type == ConsoleNotificationType::ExecuteShortcut) {
				ExecuteShortcutParams* params = (ExecuteShortcutParams*)parameter;
				switch(params->Shortcut) {
					case EmulatorShortcut::FdsEjectDisk: _mapper->EjectDisk(); break;
					case EmulatorShortcut::FdsInsertNextDisk: _mapper->InsertNextDisk(); break;
					case EmulatorShortcut::FdsInsertDiskNumber: _mapper->InsertDisk(params->Param); break;
					case EmulatorShortcut::TapePlayPause: _mapper->_tape.PlayPause(); break;
					case EmulatorShortcut::TapeSeekBack: _mapper->_tape.Seek(-10); break;
					case EmulatorShortcut::TapeSeekForward: _mapper->_tape.Seek(10); break;
					default: break;
				}
			}
		}
	};

	static constexpr uint32_t RamSize = 0x20000;
	static constexpr uint32_t MaskRomSize = 0x80000;

	uint8_t _latches = 0;
	//Latches 8-15 ($4110-$411F)
	uint8_t _latches2 = 0;
	//The newer board's built-in system (the BT040's second half), empty on the older board
	vector<uint8_t> _builtInSystem;
	uint8_t _page = 0;
	uint8_t _band = 0;
	vector<uint8_t> _ram;
	PcFdc _fdc;
	unique_ptr<BbkLpcAudio> _lpcAudio;
	uint8_t _speechByte = 0;
	bool _speechHalf = false;
	//Which way the phrase being spoken comes - whole bytes (WriteSpeechByte) or half-bytes
	//(WriteSpeech); Unknown between phrases, when the next write decides
	enum class SpeechFormat : uint8_t { Unknown, HalfByte, WholeByte };
	SpeechFormat _speechFormat = SpeechFormat::Unknown;
	bool _speechInHeader = true;
	uint8_t _speechStops = 0;
	//The older board, taken at power-on: the opened built-in ROM's, else NesConfig::Bt686Board
	bool _earlierBoard = false;
	//Whether the opened file decides the board (Layout::BoardFromFile)
	bool _boardFromFile = false;
	bool _fileEarlierBoard = false;
	//The short slots: [0] = slot 2, the system card's; [1] = slot 3, SLOT_D (see CardSlotSet)
	CardSlotSet _cardSet;
	bool _diskChecked = false;
	uint8_t _printShift = 0;
	//The page is named after the ROM, and that name only exists once the ROM is loaded
	BbkPrinter _printer;
	bool _printerNamed = false;
	shared_ptr<DiskSwapListener> _swapListener;
	//The cassette input, $4016 bit 1: the audio-visual lessons of the system card and the
	//sound cards play their tapes through it (see TapeDeck)
	TapeDeck _tape;
	//A power cycle recreates the mapper, so the disk in the drive is remembered here and put back
	//rather than the paired one - scoped to the BIOS it was put in under
	inline static string _persistedDiskRom;
	inline static string _persistedDiskPath;

	bool Latch(int i) { return (_latches >> i) & 0x01; }

	BbkPrinter& Printer()
	{
		if(!_printerNamed) {
			_printerNamed = true;
			_printer.SetRomName(FolderUtilities::GetFilename(_emu->GetRomInfo().RomFile.GetFilePath(), false));
		}
		return _printer;
	}

	string GetConfiguredDiskFolder()
	{
		const char* folder = _console->GetNesConfig().BbkDiskFolder;
		return folder[0] ? string(folder) : string();
	}

	//Puts the disk in at the first look at the drive, once the rom's path is known: the one left in
	//by the last session, else "<rom name>.img/.ima" beside it or in the disk folder
	void CheckForDiskImage()
	{
		if(_diskChecked) {
			return;
		}
		_diskChecked = true;

		string romPath = _emu->GetRomInfo().RomFile.GetFilePath();
		if(_persistedDiskRom == romPath && !_persistedDiskPath.empty() && _fdc.LoadDiskImage(_persistedDiskPath)) {
			MessageManager::Log("[BT-686] Re-mounted disk image: " + _persistedDiskPath);
			return;
		}

		string baseName = FolderUtilities::GetFilename(romPath, false);
		vector<string> folders = { FolderUtilities::GetFolderName(romPath) };
		string configured = GetConfiguredDiskFolder();
		if(!configured.empty() && configured != folders[0]) {
			folders.push_back(configured);
		}
		for(string& folder : folders) {
			for(string ext : { ".img", ".IMG", ".ima", ".IMA" }) {
				string diskPath = FolderUtilities::CombinePath(folder, baseName + ext);
				ifstream test(diskPath, ios::in | ios::binary);
				if(test) {
					test.close();
					if(_fdc.LoadDiskImage(diskPath)) {
						MessageManager::Log("[BT-686] Mounted disk image: " + diskPath);
						return;
					}
				}
			}
		}
	}

	void UpdateState()
	{
		uint8_t page = _page & 0x0F;
		if(Latch(1) && Latch(0)) {
			RemoveCpuMemoryMapping(0x8000, 0xFFFF);
		} else if(Latch(1)) {
			if(!_builtInSystem.empty() && !(_latches2 & 0x04)) {
				//Latch 10 clear: the newer board's built-in system instead of the card bay
				SetCpuMemoryMapping(0x8000, 0xFFFF, _builtInSystem.data(), (_page & 0x0F) * 0x8000, (uint32_t)_builtInSystem.size(), MemoryAccessType::Read);
			} else {
				MapSlot(_cardSet.Slots[0]);
			}
		} else if(!Latch(0)) {
			SelectPrgPage2x(0, page << 1);
		} else {
			MapSlot(_cardSet.Slots[1]);
		}
		SetMirroringType(Latch(3) ? MirroringType::Horizontal : MirroringType::Vertical);
		if(Latch(4)) {
			AddRegisterRange(0x8000, 0xFFFF, MemoryOperation::Write);
		} else {
			RemoveRegisterRange(0x8000, 0xFFFF, MemoryOperation::Write);
		}
		UpdateChr();
	}

	void MapSlot(CardSlots::Slot& slot)
	{
		if(slot.Kind == CardSlots::SlotKind::Card) {
			//A card's 32KB page: its own 74LS273 holds the whole $4500 value, and the card uses the
			//bits its size has address lines for - 16 pages on a system card, 32 on the dictionary
			//card (its speech is in 14-31)
			uint32_t size = (uint32_t)slot.Rom.size();
			uint32_t offset = (_page & ((size >> 15) - 1)) * 0x8000;
			SetCpuMemoryMapping(0x8000, 0xFFFF, slot.Rom.data(), offset, size, MemoryAccessType::Read);
		} else if(slot.Kind == CardSlots::SlotKind::RamCard) {
			uint8_t page = _page & 0x0F;
			uint32_t lower = ((page & 0x03) * 0x8000 + ((page & 0x04) ? 0x4000 : 0)) % RamSize;
			SetCpuMemoryMapping(0x8000, 0xBFFF, _ram.data(), lower, RamSize, MemoryAccessType::ReadWrite);
			uint32_t upper = Latch(5) ? RamSize - 0x4000 : (page * 0x8000 + 0x4000) % RamSize;
			SetCpuMemoryMapping(0xC000, 0xFFFF, _ram.data(), upper, RamSize, MemoryAccessType::ReadWrite);
		} else {
			RemoveCpuMemoryMapping(0x8000, 0xFFFF);
		}
	}

	bool IsBanded() { return Latch(2) || (_earlierBoard && (_latches2 & 0x08)); }

	void UpdateChr()
	{
		SelectChrPage(0, 0, ChrMemoryType::ChrRam);
		SelectChrPage(1, IsBanded() ? _band * 2 + 1 : 1, ChrMemoryType::ChrRam);
	}

	//The latches' addresses: the two groups repeating through $4100-$41FF (see the top)
	bool IsLatch(uint16_t addr) { return addr <= 0x41FF; }

protected:
	uint16_t GetPrgPageSize() override { return 0x4000; }
	uint16_t GetChrPageSize() override { return 0x1000; }
	uint32_t GetChrRamSize() override { return 0x8000; }
	uint16_t GetChrRamPageSize() override { return 0x1000; }
	uint32_t GetWorkRamSize() override { return 0x2000; }
	uint32_t GetWorkRamPageSize() override { return 0x2000; }
	bool ForceWorkRamSize() override { return true; }
	uint32_t GetSaveRamSize() override { return 0; }
	uint16_t RegisterStartAddress() override { return 0x4100; }
	uint16_t RegisterEndAddress() override { return 0x4700; }
	bool AllowRegisterRead() override { return true; }
	bool EnableCpuClockHook() override { return true; }
	bool EnableVramAddressHook() override { return true; }
	//Its clone PPU, like the YuXing machines', has no 2C02 race where a $2002 read one dot before
	//vblank cancels the flag: the menus poll $2002 for vblank after switching the screen on and
	//clear it there, and losing the race left a frame of the old name table in the new tiles
	bool EnablePpuNmiSuppressRace() override { return false; }

	//Dendy timing, as the YuXing machines'. The word processor draws its menu bar from the right
	//name table and switches to the left one a fixed delay after the NMI that follows its
	//screen updates. With the NMI 20 lines before the frame, the switch lands on line 17, under
	//the bar's 16-pixel text, at the same point every frame. With PAL's 70-line vblank it came on
	//line 11, cutting the tops off the bar's text, and within a few dots of the PPU's
	//line advance, so the picture jumped a line whenever the updates took longer.
	//313 lines rather than 312, as on the YuXing machines: the boot waits for vblank by polling
	//$2002 while its NMI handler reads it too, and a frame of a whole number of CPU cycles
	//(312 lines) keeps the poll losing that race for ever.
	int32_t GetDendyScanlineCount() override { return 313; }
	int32_t GetDendyNmiScanline() override { return 292; }

	void InitMapper() override
	{
		//Floppy writes follow the machine's write-protect setting (NesConfig::FloppyWriteProtected)
		_fdc.SetWriteProtectSource(&_console->GetNesConfig().FloppyWriteProtected);

		RemoveRegisterRange(0x4100, 0x4700, MemoryOperation::Any);
		AddRegisterRange(0x4100, 0x410F, MemoryOperation::Any);
		AddRegisterRange(0x4200, 0x4207, MemoryOperation::Write);
		AddRegisterRange(0x4300, 0x4307, MemoryOperation::Read);
		AddRegisterRange(0x4500, 0x4500, MemoryOperation::Write);
		AddRegisterRange(0x4600, 0x4600, MemoryOperation::Any);
		AddRegisterRange(0x4700, 0x4700, MemoryOperation::Write);
		AddRegisterRange(0x4016, 0x4016, MemoryOperation::Read);
		_tape.Init(_emu, _console);

		//What static RAM holds at power-on, the same every time here. Not zero: the word processor
		//counts a RAM page as a saved file when the page's checksum bytes match the sum and XOR of
		//its contents, which an all-zero page does - every page then listed as a file with an empty
		//name. Nor one value throughout: the built-in TV program takes the slot for its card when
		//the slot reads at $FFFE-$FFFF what it does at $90B5-$90B6, and then starts the RAM
		//through its reset vector - $FFFF, for RAM all of one value.
		_ram.resize(RamSize);
		uint32_t noise = 0x2545F491;
		for(uint8_t& value : _ram) {
			noise ^= noise << 13;
			noise ^= noise >> 17;
			noise ^= noise << 5;
			value = (uint8_t)(noise >> 24);
		}
		SetCpuMemoryMapping(0x6000, 0x7FFF, 0, PrgMemoryType::WorkRam);
		_fdc.Reset();
		_fdc.SetSilentWithoutDisk(true);
		_diskChecked = false;
		//The card writes the end of a phrase the moment the chip takes the last byte, while
		//it still holds a FIFO's worth to speak - the reset waits for those, as on the Dr. PC Jr.
		_lpcAudio.reset(new BbkLpcAudio(_console, BbkLpcAudio::LpcVariant::Yuxing));
		_lpcAudio->DeferResetUntilSpoken();
		//8KHz; a frame every 25ms on the older board, 20ms on the newer (see the top)
		_earlierBoard = _boardFromFile ? _fileEarlierBoard : _console->GetNesConfig().Bt686Board == Bt686Board::Earlier;
		_lpcAudio->SetTiming(8000, _earlierBoard ? 200 : 160);
		AddRegisterRange(0x4110, 0x41FF, MemoryOperation::Any);
		_lpcAudio->Reset();
		EndSpeechPhrase();
		if(!_swapListener) {
			_swapListener.reset(new DiskSwapListener(this));
			_emu->GetNotificationManager()->RegisterNotificationListener(_swapListener);
		}

		//The slots: what they held before a power cycle of the same file, else the file's own
		for(int slot : _cardSet.PowerOn()) {
			MessageManager::DisplayMessage("BT-686", "The card in slot " + std::to_string(slot + 2) + " could not be read: " + CardSlots::DisplayPath(CardSlots::Remembered.Paths[slot]));
		}
		UpdateState();
	}

	void Reset(bool softReset) override
	{
		//The cards chosen since the last reset go in now
		_cardSet.ApplyPending();

		//The reset line clears the latches and the page register: page 0 of the mask ROM
		_latches = 0;
		_latches2 = 0;
		_page = 0;
		_printer.Reset();
		UpdateState();
	}

	//The band is the last name table row on the bus, whoever put it there. Not the attribute
	//bytes: they all sit in the last band's rows.
	void NotifyVramAddressChange(uint16_t addr) override
	{
		if(IsBanded() && addr >= 0x2000 && addr < 0x3000 && (addr & 0x3FF) < 0x3C0) {
			uint8_t band = (uint8_t)((addr >> 8) & 0x03);
			if(band != _band) {
				_band = band;
				UpdateChr();
			}
		}
	}

	void ProcessCpuClock() override
	{
		BaseProcessCpuClock();
		_fdc.Clock();
		_lpcAudio->Clock();
		_printer.Clock();
		_tape.Clock();
	}

	void GetMemoryRanges(MemoryRanges& ranges) override
	{
		BaseMapper::GetMemoryRanges(ranges);
		ranges.AddHandler(MemoryOperation::Read, 0x4016);
		ranges.SetAllowOverride();
	}

	uint8_t ReadRegister(uint16_t addr) override
	{
		if(addr == 0x4016) {
			uint8_t value = ((NesControlManager*)_console->GetControlManager())->ReadRam(addr);
			//Joined to whatever else drives the line, as the YuXing game card's is: quiet unless a tape plays
			if(_tape.GetBit()) {
				value |= 0x02;
			}
			return value;
		}
		if(IsLatch(addr)) {
			SetLatch(addr);
			return _console->GetMemoryManager()->GetOpenBus();
		}
		if((addr & 0xFFF8) == 0x4300) {
			CheckForDiskImage();
			_fdc.MarkActivity();
			return _fdc.Read((uint8_t)(addr & 0x07));
		}
		if(addr == 0x4600) {
			return _lpcAudio->IsReady() ? 0x80 : 0x00;
		}
		return _console->GetMemoryManager()->GetOpenBus();
	}

	void WriteRegister(uint16_t addr, uint8_t value) override
	{
		if(addr >= 0x8000) {
			//Latch 4: the bank register
			_page = value;
			UpdateState();
		} else if(IsLatch(addr)) {
			SetLatch(addr);
		} else if((addr & 0xFFF8) == 0x4200) {
			CheckForDiskImage();
			_fdc.MarkActivity();
			switch(addr & 0x07) {
				case 0: _fdc.Write(7, value); break;
				case 1: _fdc.Write(2, value); break;
				case 5: _fdc.Write(5, value); break;
				default: break;
			}
		} else if(addr == 0x4500) {
			_page = value;
			UpdateState();
		} else if(addr == 0x4600) {
			WriteSpeechPort(value);
		} else if(addr == 0x4700) {
			_printShift = (uint8_t)((_printShift << 1) | (value >> 7));
		}
	}

	//The older board takes only whole bytes: a half-byte phrase never shows the header's $FC
	//and goes unspoken. The newer one goes by a phrase's first write - a nibble ($C0-$CF) for the
	//half-byte cards, a header byte for the whole-byte ones. Not by an $FF: the whole-byte cards
	//pad a phrase's end with 24 of them, and V2.0 checks for the chip with three at power-on - an
	//$FF between phrases says nothing, and once taken as a whole-byte phrase's start it would
	//have left the half-byte card started after them (the dictionary card, from the run-from-RAM
	//item) unheard.
	//Nor do the half-byte cards' reset and end codes, $00 and $DF: the cards made from the mapper
	//241 cartridges start every phrase with a $00. (A whole-byte phrase's header is skipped up to
	//its $FC anyway, so passing over such a byte there loses nothing.)
	void WriteSpeechPort(uint8_t value)
	{
		if(_speechFormat == SpeechFormat::Unknown) {
			if(value == 0xFF || value == 0x00 || value == 0xDF) {
				return;
			}
			bool nibble = (value & 0xF0) == 0xC0;
			_speechFormat = nibble && !_earlierBoard ? SpeechFormat::HalfByte : SpeechFormat::WholeByte;
		}
		if(_speechFormat == SpeechFormat::HalfByte) {
			WriteSpeech(value);
		} else {
			WriteSpeechByte(value);
		}
	}

	//The end of a phrase, either way: the next one starts from a reset decoder, and its first
	//write says which way it comes
	void EndSpeechPhrase()
	{
		_speechFormat = SpeechFormat::Unknown;
		_speechHalf = false;
		_speechInHeader = true;
		_speechStops = 0;
	}

	void WriteSpeech(uint8_t value)
	{
		if((value & 0xF0) == 0xC0) {
			if(!_speechHalf) {
				_speechByte = value & 0x0F;
			} else {
				_lpcAudio->WriteData((uint8_t)(_speechByte | (value << 4)));
			}
			_speechHalf = !_speechHalf;
		} else if(value == 0x00) {
			EndSpeechPhrase();
			_lpcAudio->WriteControl(0);
			_lpcAudio->WriteControl(1);
		}
	}

	//V2.0: the header goes up to its $FC, the frames go to the decoder, and the run of $FF
	//after them ends the phrase. A single $FF can be frame data, so the run has to reach a few
	//bytes before it counts - the ones before that are stop codes the decoder ends on anyway.
	void WriteSpeechByte(uint8_t value)
	{
		if(_speechInHeader) {
			if(value == 0xFC) {
				_speechInHeader = false;
				_speechStops = 0;
			}
			return;
		}
		if(value == 0xFF && ++_speechStops == 4) {
			EndSpeechPhrase();
			_lpcAudio->WriteControl(0);
			_lpcAudio->WriteControl(1);
			return;
		} else if(value != 0xFF) {
			_speechStops = 0;
		}
		_lpcAudio->WriteData(value);
	}

	void SetLatch(uint16_t addr)
	{
		uint8_t bit = (uint8_t)(1 << ((addr >> 1) & 0x07));
		if(addr & 0x10) {
			//Latches 8-15
			uint8_t latches2 = (addr & 0x01) ? (uint8_t)(_latches2 | bit) : (uint8_t)(_latches2 & ~bit);
			if(latches2 != _latches2) {
				_latches2 = latches2;
				UpdateState();
			}
			return;
		}
		uint8_t latches = (addr & 0x01) ? (uint8_t)(_latches | bit) : (uint8_t)(_latches & ~bit);
		if(latches != _latches) {
			if((_latches & 0x80) && !(latches & 0x80)) {
				Printer().WriteData(_printShift);
			}
			_latches = latches;
			UpdateState();
		}
	}

	void SaveBattery() override
	{
		BaseMapper::SaveBattery();
		if(_fdc.IsDirty()) {
			_fdc.SaveDiskImage();
		}
	}

	void Serialize(Serializer& s) override
	{
		BaseMapper::Serialize(s);
		SV(_latches);
		SV(_latches2);
		SV(_page);
		SV(_band);
		SVVector(_ram);
		SV(_fdc);
		SV(_lpcAudio);
		SV(_speechByte);
		SV(_speechHalf);
		SV(_speechFormat);
		SV(_speechInHeader);
		SV(_speechStops);
		SV(_printShift);
		SV(_printer);
		SV(_tape);
		//The state's cards and board, against this session's: the state still loads - only the
		//cards' ROM is not in it - but the machine it was saved on was not this one
		CardSlots::Slot* slots = _cardSet.Slots;
		uint8_t slotKind2 = (uint8_t)slots[0].Kind;
		uint8_t slotKind3 = (uint8_t)slots[1].Kind;
		uint32_t slotCrc2 = slots[0].Crc;
		uint32_t slotCrc3 = slots[1].Crc;
		bool earlierBoard = _earlierBoard;
		SV(slotKind2);
		SV(slotKind3);
		SV(slotCrc2);
		SV(slotCrc3);
		SV(earlierBoard);
		if(!s.IsSaving()) {
			if(slotKind2 != (uint8_t)slots[0].Kind || slotCrc2 != slots[0].Crc || slotKind3 != (uint8_t)slots[1].Kind || slotCrc3 != slots[1].Crc) {
				MessageManager::DisplayMessage("BT-686", "This state was saved with other cards in the slots.");
			}
			if(earlierBoard != _earlierBoard) {
				MessageManager::DisplayMessage("BT-686", "This state was saved on the other main board.");
			}
			UpdateState();
		}
	}

	//A card is a power of two of 32KB pages: its page register's low bits are its address lines
	static bool IsCardSize(size_t size)
	{
		return size >= 0x8000 && (size & (size - 1)) == 0;
	}

	//What a file is to the BT-686: a built-in ROM alone (the newer board's with its built-in system,
	//1MB); a known card; or an older image, the built-in ROM with a card after it - which also makes
	//a cartridge turned into a card one
	static CardSlots::FileRole Classify(vector<uint8_t>& prg, bool& exact)
	{
		if((prg.size() == MaskRomSize && BoardOfRom(prg) != RomBoard::None) || HasBuiltInSystem(prg)) {
			return CardSlots::FileRole::MainRom;
		}
		if(IsBt686(prg)) {
			exact = false;
			prg.erase(prg.begin(), prg.begin() + MaskRomSize);
			return IsCardSize(prg.size()) ? CardSlots::FileRole::Card : CardSlots::FileRole::None;
		}
		exact = true;
		return IsKnownCard(CRC32::GetCRC(prg.data(), prg.size())) ? CardSlots::FileRole::Card : CardSlots::FileRole::None;
	}

public:
	HuatongBt686()
	{
		_cardSet.Machine = "bt686";
		_cardSet.OffersRamCard = true;
		_cardSet.Classify = Classify;
	}

	//The cards known by their CRC32 alone, for a file that holds just the card: the four system
	//cards - V1.0 (no version on the label; HT-DOS V1.0), V2.0 in two releases (the earlier still
	//HT-DOS V1.0) and V3.0 - the English dictionary card, and two cards made from mapper 241
	//speech cartridges (their bank and speech accesses moved to the BT-686's)
	static constexpr uint32_t KnownCardCrcs[] = {
		0x048168E4, 0xEA66AC41, 0x0A304C7A, 0xE7976C10, 0xDBD1A903, 0x7B204578, 0x78A9FE15
	};
	//The built-in ROMs' CRC32s: the older board's (BT686-3) and the newer board's BT040 - its reset
	//half and its built-in system
	static constexpr uint32_t OlderRomCrc = 0xB4300B49;
	static constexpr uint32_t NewerRomCrc = 0x5E8FCE83;
	static constexpr uint32_t BuiltInSystemCrc = 0x7DFD0011;

	enum class RomBoard { None, Newer, Older };

	//Whose built-in ROM the first 512KB of a PRG is
	static RomBoard BoardOfRom(vector<uint8_t>& prgRom)
	{
		if(prgRom.size() < MaskRomSize) {
			return RomBoard::None;
		}
		uint32_t crc = CRC32::GetCRC(prgRom.data(), MaskRomSize);
		return crc == OlderRomCrc ? RomBoard::Older : crc == NewerRomCrc ? RomBoard::Newer : RomBoard::None;
	}

	//The newer board's whole BT040: its reset half, then its built-in system
	static bool HasBuiltInSystem(vector<uint8_t>& prgRom)
	{
		return prgRom.size() == MaskRomSize * 2 && BoardOfRom(prgRom) == RomBoard::Newer &&
			CRC32::GetCRC(prgRom.data() + MaskRomSize, MaskRomSize) == BuiltInSystemCrc;
	}

	//An image that starts with a built-in ROM: alone, the machine with its short slots empty, and
	//whatever follows it the card in slot 2 - a system card, the dictionary card, or a cartridge
	//made into a card. The way the machine was first loaded, and still read.
	static bool IsBt686(vector<uint8_t>& prgRom)
	{
		return BoardOfRom(prgRom) != RomBoard::None;
	}

	static bool IsKnownCard(uint32_t prgCrc)
	{
		for(uint32_t crc : KnownCardCrcs) {
			if(crc == prgCrc) {
				return true;
			}
		}
		return false;
	}

	struct Layout
	{
		CardSlots::Slot Slots[2];
		string RomPath;
		//The opened file holds the built-in ROM, so its board is the machine's
		bool BoardFromFile = false;
		bool EarlierBoard = false;
		//The newer board's built-in system, if its file has it
		vector<uint8_t> BuiltInSystem;
	};

	enum class AssembleResult { NotBt686, Ready, Failed };

	//Puts the machine together before the mapper is built. The built-in ROM's own file is the
	//machine with both short slots empty; an older image is the built-in ROM with its card in slot
	//2; a card alone goes in slot 2 on the built-in ROM from a file of it in the card's folder, the
	//folder above, or Mesen's own - the board's (the setting's) if there is one, else the other
	//board's. Either way with a card in, the RAM card is in slot 3, as on a machine set up to run. The
	//PRG left is the built-in ROM; the cards go to the slots (SetLayout).
	static AssembleResult Assemble(VirtualFile& romFile, RomData& romData, Layout& layout, Bt686Board board)
	{
		vector<uint8_t>& prg = romData.PrgRom;
		vector<uint8_t> builtIn;
		vector<uint8_t> card;
		if(IsBt686(prg)) {
			layout.BoardFromFile = true;
			layout.EarlierBoard = BoardOfRom(prg) == RomBoard::Older;
			builtIn.assign(prg.begin(), prg.begin() + MaskRomSize);
			if(HasBuiltInSystem(prg)) {
				layout.BuiltInSystem.assign(prg.begin() + MaskRomSize, prg.end());
			} else {
				card.assign(prg.begin() + MaskRomSize, prg.end());
			}
		} else if(IsKnownCard(romData.Info.Hash.PrgCrc32)) {
			card = prg;
			RomBoard wanted = board == Bt686Board::Earlier ? RomBoard::Older : RomBoard::Newer;
			string romFolder = FolderUtilities::GetFolderName(romFile.GetFilePath());
			string wantedPath;
			string otherPath;
			for(string& folder : CardSlots::MainRomFolders(romFolder)) {
				CardSlots::FolderScan scan = CardSlots::ScanFolder(folder, "bt686", Classify);
				for(string& path : scan.MainRoms) {
					vector<uint8_t> rom;
					if(!CardSlots::ReadPrg(path, rom)) {
						continue;
					}
					string& found = BoardOfRom(rom) == wanted ? wantedPath : otherPath;
					if(found.empty()) {
						found = path;
					}
				}
				if(!wantedPath.empty()) {
					break;
				}
			}
			string& path = wantedPath.empty() ? otherPath : wantedPath;
			if(path.empty() || !CardSlots::ReadPrg(path, builtIn)) {
				MessageManager::DisplayMessage("BT-686", "No file of a built-in ROM (CRC32 B4300B49 or 5E8FCE83) beside the card: " + romFolder);
				return AssembleResult::Failed;
			}
			MessageManager::Log("[BT-686] Built-in ROM: " + CardSlots::DisplayPath(path));
			if(wantedPath.empty()) {
				MessageManager::DisplayMessage("BT-686", string("No file of the ") + (wanted == RomBoard::Older ? "older" : "newer") + " board's built-in ROM: the other board's is used.");
			}
			if(HasBuiltInSystem(builtIn)) {
				layout.BuiltInSystem.assign(builtIn.begin() + MaskRomSize, builtIn.end());
			}
			builtIn.resize(MaskRomSize);
		} else {
			return AssembleResult::NotBt686;
		}
		if(!card.empty() && !IsCardSize(card.size())) {
			MessageManager::DisplayMessage("BT-686", "The card's size is not a power of two of 32KB pages.");
			return AssembleResult::Failed;
		}

		layout.RomPath = romFile.GetFilePath();
		if(!card.empty()) {
			layout.Slots[0].Kind = CardSlots::SlotKind::Card;
			layout.Slots[0].Crc = CRC32::GetCRC(card.data(), card.size());
			layout.Slots[0].Path = romFile.GetFilePath();
			layout.Slots[0].Rom = std::move(card);
			layout.Slots[1].Kind = CardSlots::SlotKind::RamCard;
		}
		prg = builtIn;
		return AssembleResult::Ready;
	}

	void SetLayout(Layout& layout)
	{
		for(int i = 0; i < 2; i++) {
			_cardSet.Initial[i] = std::move(layout.Slots[i]);
		}
		_cardSet.RomPath = layout.RomPath;
		_boardFromFile = layout.BoardFromFile;
		_fileEarlierBoard = layout.EarlierBoard;
		_builtInSystem = std::move(layout.BuiltInSystem);
	}

	bool IsEarlierBoard() { return _earlierBoard; }
	bool IsBoardFromFile() { return _boardFromFile; }

	vector<string> GetSlotMenu() override
	{
		return _cardSet.Menu();
	}

	//A card for a slot from the menu, in at the next reset
	void ChooseSlot(int slot, int choice) override
	{
		if(slot < 0 || slot > 1) {
			return;
		}
		CardSlots::Slot chosen;
		string error = _cardSet.ReadChoice(choice, chosen);
		if(!error.empty()) {
			MessageManager::DisplayMessage("BT-686", error);
			return;
		}
		auto lock = _emu->AcquireLock();
		_cardSet.Choose(slot, std::move(chosen));
		MessageManager::DisplayMessage("BT-686", "Slot " + std::to_string(slot + 2) + ": in at the next reset.");
	}

	vector<string> GetDiskFileList()
	{
		string folder = GetConfiguredDiskFolder();
		if(folder.empty()) {
			folder = FolderUtilities::GetFolderName(_emu->GetRomInfo().RomFile.GetFilePath());
		}
		vector<string> files = FolderUtilities::GetFilesInFolder(folder, { ".img", ".ima" }, false);
		std::sort(files.begin(), files.end());
		return files;
	}

	uint32_t GetDiskCount() { return (uint32_t)GetDiskFileList().size(); }

	string GetCurrentDiskFilename() { return _fdc.IsDiskInserted() ? _fdc.GetDiskFilename() : ""; }

	TapeDeck* GetTapeDeck() override { return &_tape; }

	void EjectDisk()
	{
		auto lock = _emu->AcquireLock();
		if(_fdc.IsDiskInserted()) {
			MessageManager::DisplayMessage("BT-686", "Disk ejected: " + FolderUtilities::GetFilename(_fdc.GetDiskFilename(), true));
			_fdc.EjectDisk(); //Saves pending changes first
		}
		_persistedDiskRom.clear();
		_persistedDiskPath.clear();
	}

	void InsertDisk(uint32_t index)
	{
		auto lock = _emu->AcquireLock();
		vector<string> disks = GetDiskFileList();
		if(index < disks.size()) {
			_fdc.SaveDiskImage();
			if(_fdc.LoadDiskImage(disks[index])) {
				_diskChecked = true;
				_persistedDiskRom = _emu->GetRomInfo().RomFile.GetFilePath();
				_persistedDiskPath = disks[index];
				MessageManager::DisplayMessage("BT-686", "Disk inserted: " + FolderUtilities::GetFilename(disks[index], true));
			}
		}
	}

	void InsertNextDisk()
	{
		vector<string> disks = GetDiskFileList();
		if(disks.empty()) {
			return;
		}
		int current = -1;
		for(size_t i = 0; i < disks.size(); i++) {
			if(disks[i] == _fdc.GetDiskFilename()) {
				current = (int)i;
				break;
			}
		}
		InsertDisk((uint32_t)((current + 1) % disks.size()));
	}
};
