#pragma once
#include "pch.h"
#include "NES/BaseMapper.h"
#include "NES/BaseNesPpu.h"
#include "NES/NesConsole.h"
#include "NES/NesControlManager.h"
#include "NES/NesCpu.h"
#include "NES/NesMemoryManager.h"
#include "NES/Input/PecKeyMatrix.h"
#include "NES/Input/ZechengKeyMatrix.h"
#include "NES/Mappers/CardSlots.h"
#include "NES/Mappers/Unlicensed/AppleDiskII.h"
#include "NES/Mappers/Unlicensed/TapeDeck.h"
#include "Shared/NotificationManager.h"
#include "Shared/MessageManager.h"
#include "Utilities/ArchiveReader.h"
#include "Utilities/CRC32.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/Serializer.h"

//Dongda (东达) PEC-586 family - the "Pyramid" (金字塔) home computers: PEC-586, PEC-686F and
//PEC-9588, 512KB of ROM holding their programming languages and games. NES 2.0 mapper 257
//(UNIF PEC-586).
//The files in circulation call it mapper 179, which is a different board.
//
//Registers: $5000-$5FFF, decoded by A8-A10 only. $5000 is the one that matters:
// - bit 4: a 32KB bank, bits 2-0, of the lower 256KB.
// - PEC-586/686F, bit 4 clear: $8000-$FFFF shows the upper 256KB through a fixed address
//   swap - each 1KB of the window is the last 1KB of one 8KB block - which is where the
//   reset code lives. Bit 6 then puts an 8KB bank, (bits 3-0) + $20 (+ $10 for bit 5), at
//   $8000.
// - PEC-9588, bit 4 clear: a 16KB bank at $8000, bits 3-0 (+ $10 for bit 5), and the last
//   16KB at $C000 - or, with bit 6 set, the one before it, and $1C when bits 3-2 are set too.
//   The reference emulator tests the whole byte for that last case (>= $6C), but the BIOS
//   only ever writes $6C itself, while the built-in turtle graphics write $EB - $6B plus the
//   bitmap bit - and run on in $C000-$FFFF. It boots like an Apple II, from the top of the ROM.
// - bits 4-3 both set: horizontal mirroring, otherwise vertical (a tank game on the PEC-586 starts
//   with $58 and needs horizontal). A PEC-9588 slot card wires the nametables itself, the other way
//   round: bit 3 set is vertical, clear horizontal (the same game on the 256KB learning card starts with $35).
// - bit 7: the bitmap mode below.
//$5300 (PEC-586/686F) and $5500 (PEC-9588) bit 2 is the cassette input, $5100 bit 0 its
//output and the printer strobe, $5200 the printer data. The input takes a TapeDeck: a playing
//tape's bit is joined to the protection chip's in reads of that register; the output and the
//printer are not connected. Otherwise reads of the block return the chip's bits (see below).
//The PEC-9388 reads its cassette in $4016 bit 7 instead (the tape programs on its plug-in
//cards), and the ZeCheng-keyboard cartridges in $5500 bit 7.
//A PEC-9588 system card (the same 512KB on a plug-in card, dumped from one) has the cassette on
//$4016 instead: bit 2 of a read is the input, and the output toggles a bit of $4016 writes, with the
//tape routines' delays shortened to match; it banks and reads its keyboard as the cartridge does.
//The PEC-9588's floppy drive is an Apple II Disk II controller at $5600 + slot*16 (the BIOS uses
//slot 1, $5610-$561F; see AppleDiskII). Its DOS is DOS 3.3's code with its own disk: 14 sectors a
//track in 6-and-2 (its RWTS's interleave at $BEB8), 41 tracks formatted (0-40) - so an image is
//41 x 14 x 256 = 146,944 bytes, the sectors in the DOS's order (.dsk; 35-40 tracks are taken
//too). Disks come as on the BT-686: "<rom name>.dsk" beside the ROM or in the disk folder at the
//first look at the drive, or from the Game menu out of that folder; written back when the motor
//stops, as the DOS stops it after each command. With no disk in, a running drive reads noise.
//
//Bitmap mode: the background is 1 bit per pixel. A tile in an even nametable column takes its
//first plane, one in an odd column its second, for both colour bits; and the pattern table
//follows the nametable row instead of $2000 - the upper 16 rows use $0000, the rest $1000.
//So 8KB of CHR RAM covers the whole screen with 512 private tiles a half. Sprites are colored
//two entries further into their palette, as the reference emulator has it: the menus' blinking
//cursor is drawn in color 1 of a palette whose only visible entry is color 3.
//
//Keyboard: the PEC-586 key matrix (see PecKeyMatrix) on $4016/$4017. A key that is down reads
//as 1 in bits 1, 4 and 6 of $4017: the PEC-9388 takes bit 6, which would otherwise be open bus
//(always 1, every key held); the other machines' code shifts or masks bit 6 away.
//
//Slot cards (PEC-9388, measured on one): the menu's slot 2/3 entries leave "SELECTSLOTTWO" or
//"SELECTSLOTTHREE" in the nametable and restart, and the boot code reads it back and switches with
//$5000 = $70, $5400 = $70, $5000 = $30 (slot 2) or $50 (slot 3). With bit 4 set, bit 5 picks slot 2
//and bit 6 slot 3; what goes to $5400 made no difference on the machine, and the cards' own code
//switches banks with plain $5000 writes. The card then has $8000-$FFFF, a 32KB bank from bits 2-0;
//an empty slot reads as floating bus. A plain card (one 27C512) wires bit 0 alone, so the bank
//wraps at the card's size; a 128KB card with its own decoder (a 24-pin chip, markings ground off)
//shows $33 as $32, so a bank past the end of a file that is not a power of two reads as the last
//one. The cards are files of their own, one card each, put in from the Game menu out of the
//cards in the opened file's folder (see CardSlots): opening a character card (the main ROM, which
//sits in slot 1) leaves slots 2 and 3 empty, opening a card puts it in its slot on a character card
//found beside it (the T1037 if there is one: the same software, unprotected, so a card starts a
//second sooner).
//Older files still work: <rom>.slot2.bin / <rom>.slot3.bin next to the ROM, or any other file in
//the ROM's archive whose name starts with "slot2" or "slot3", fill the slots at the first power-on.
//The rest is the boot code's own: it finds a 16-byte header through the card's vectors, checks the
//card against a checksum kept in its $FFFE/$FFFF, copies a page of start-up code into RAM and the
//title characters into the pattern table, and jumps to the code. (The PEC-586's copy of that code
//has the checks and the decoding NOPed out, so it cannot load these cards.)
//The PEC-9588 has slots 2 and 3 as well, picked with the same $5000 values and banked the same way,
//but loads nothing: its menu's slot entries write $30 or $50, check for $16 at the card's $FFF9
//(restarting the machine without it) and jump through the card's reset vector with that value
//still in A. A card keeps the value and ORs its bank numbers into it, so it runs from either slot.
//Its cards (one known, a 256KB PB learning card) call the machine's own ROM with $5000 = 0, so they
//work only on a PEC-9588, and the PEC-9388's only on a PEC-9388 ($FF at $FFF9). They are put in as
//the PEC-9388's are; a card opened on its own goes in slot 2 on a PEC-9588 ROM found beside it,
//the cartridge's if it is there.
//
//Protection chip (measured on a PEC-9388 with test code run from RAM): every $54xx write steps a
//small state machine on bits 7, 6 and 4 of the value, and reads of the block give its answer in
//bits 2-0 - only when read right after the write, as the boot code does:
// - from rest: 1x/3x answers 1 and is remembered; anything else answers 0;
// - after that: 1x/3x again answers 1, Dx/Fx answers 2 and is remembered, anything else 0;
// - after that: 8x/Ax answers 4, anything else 0 (1x/3x as well); then it starts over.
//Bit 3 latches whether 1x/3x went to $5400 while $5000 bit 4 was set (1 at power-on). Bit 5 is 1
//from power-on until a Cx write right after the 4; the boot code's check, which ends that way, wants
//it set again each time it starts over, and starts with a $5700 write, which is taken here as what
//sets it (not measured). The PEC-586's table of fixed answers is what this gives in the order the
//boot code checks it.
//
//PEC-9388 boot: its code at $6000-$64FF is the XOR of five 1,280-byte windows of the ROM, with
//pointers taken from $8001-$8008 XOR an 8-byte key. A ROM with "PYRAMID" at $8009 has the key built
//by a protected loader at $8010 from checksums, the frame count and the chip's answers to key & $90;
//one without it uses a key of 0. The loader also runs LXA #$07, whose result depends on a constant
//that varies between 6502s: the machine's CPU gives 6 there (constant $EE, A = 0), which the key
//needs; the NES's gives 7.
//
//Two 512KB learning cartridges (BIT Corp. 1989 inside) sit on this board too, with circulating
//dumps that say mapper 170 - the number the reference emulator gave this board, and a different
//one in MesenCE - so they are known by their PRG CRC32 (IsZechengCart). They use none of the
//computers' banking: $5000 bits 3-0 pick a 32KB bank of the whole ROM. The mirroring and bitmap
//bits work as above. Their keyboard is the ZeCheng type (see ZechengKeyMatrix), and $5500 reads
//a DIP setting in bits 5-4 (bit 7 is the cassette input, bit 6 unused); the reference emulator
//steps it on every reset through four values it names after brands, so 0 is used here. They run
//on Dendy timing.
//
//A third learning cartridge with the same keyboard (BIT Corp. 1989 inside as well) comes as mapper
//170, but banks as the PEC-586/686F do: its reset code is in the upper 256KB's swapped window.
class DongdaPec586 : public BaseMapper, public ICardSlotMachine, public ITapePort
{
public:
	static bool IsZechengCart(uint32_t prgCrc)
	{
		return prgCrc == 0x836CDDEF || prgCrc == 0x428C1C1D;
	}

	static bool HasZechengKeyboard(uint32_t prgCrc)
	{
		return IsZechengCart(prgCrc) || prgCrc == 0x44479A27;
	}

private:
	//The PEC-9588 cartridge and the system card (see the header)
	static constexpr uint32_t Pec9588CartridgeCrc = 0xFE31765B;
	static bool Is9588(uint32_t prgCrc)
	{
		return prgCrc == Pec9588CartridgeCrc || prgCrc == 0x8E6B53DA;
	}

	//PEC-9388 main ROMs, with and without the protected loader: their CPU's LXA constant (see the header)
	static bool Is9388(uint32_t prgCrc)
	{
		return prgCrc == 0xF1371ED2 || prgCrc == 0xA385B194;
	}

	static constexpr uint8_t ZechengDip = 0x00;

	bool _zecheng = false;
	bool _zechengKeyboard = false;
	bool _kbdArmed = false;

	//The protection chip (see the header): its step (0 = at rest, 3 = after the 4), its answer, and
	//the bit 3 and bit 5 latches
	uint8_t _chipStep = 0;
	uint8_t _chipAnswer = 0;
	bool _chipBit3 = true;
	bool _chipBit5 = true;

	void ChipWrite(uint8_t value)
	{
		uint8_t bits = (value >> 4) & 0x0D;
		bool first = bits == 0x01;
		bool second = bits == 0x0D;
		bool third = bits == 0x08;
		if(_chipStep == 3 && (value & 0xF0) == 0xC0) {
			_chipBit5 = false;
		}
		if(_regs[0] & 0x10) {
			_chipBit3 = first;
		}
		if(_chipStep == 1 && second) {
			_chipAnswer = 2;
			_chipStep = 2;
		} else if(_chipStep == 2) {
			_chipAnswer = third ? 4 : 0;
			_chipStep = third ? 3 : 0;
		} else {
			_chipAnswer = first ? 1 : 0;
			_chipStep = first ? 1 : 0;
		}
	}

	bool _is9588 = false;
	uint8_t _regs[8] = {};

	//The cassette input: the register a tape's bit is read in, and the bit (see the header)
	TapeDeck _tape;
	uint16_t _tapeAddr = 0;
	uint8_t _tapeMask = 0;

	//The PEC-9588's floppy drive (see the header)
	static AppleDiskII::Geometry DiskGeometry()
	{
		AppleDiskII::Geometry g;
		g.Sectors = 14;
		const uint8_t interleave[14] = { 0x0, 0xB, 0x9, 0x7, 0x5, 0x3, 0x1, 0xC, 0xA, 0x8, 0x6, 0x4, 0x2, 0xD };
		memcpy(g.Interleave, interleave, sizeof(interleave));
		g.MinTracks = 35;
		g.MaxTracks = 41;
		//The Apple II's density with 14 sectors where it has 16: its first try at a track, with 40
		//sync bytes between sectors, just overruns the 128 it starts with, as DOS 3.3 means it to
		g.TrackNibbles = 6656 * 14 / 16;
		return g;
	}
	AppleDiskII _disk = AppleDiskII(DiskGeometry());
	bool _diskChecked = false;
	//A power cycle recreates the mapper, so the disk in the drive is remembered here and put back,
	//scoped to the ROM it was put in under
	inline static string _persistedDiskRom;
	inline static string _persistedDiskPath;

	class DiskSwapListener final : public INotificationListener
	{
	private:
		DongdaPec586* _mapper;

	public:
		DiskSwapListener(DongdaPec586* mapper) : _mapper(mapper) {}

		void ProcessNotification(ConsoleNotificationType type, void* parameter) override
		{
			if(type == ConsoleNotificationType::ExecuteShortcut) {
				ExecuteShortcutParams* params = (ExecuteShortcutParams*)parameter;
				switch(params->Shortcut) {
					case EmulatorShortcut::FdsEjectDisk: if(_mapper->_is9588) { _mapper->EjectDisk(); } break;
					case EmulatorShortcut::FdsInsertNextDisk: if(_mapper->_is9588) { _mapper->InsertNextDisk(); } break;
					case EmulatorShortcut::FdsInsertDiskNumber: if(_mapper->_is9588) { _mapper->InsertDisk(params->Param); } break;
					case EmulatorShortcut::TapePlayPause: _mapper->_tape.PlayPause(); break;
					case EmulatorShortcut::TapeSeekBack: _mapper->_tape.Seek(-10); break;
					case EmulatorShortcut::TapeSeekForward: _mapper->_tape.Seek(10); break;
					default: break;
				}
			}
		}
	};
	shared_ptr<DiskSwapListener> _swapListener;

	string GetConfiguredDiskFolder()
	{
		const char* folder = _console->GetNesConfig().BbkDiskFolder;
		return folder[0] ? string(folder) : string();
	}

	//The disk at the first look at the drive, once the ROM's path is known: the one left in by the
	//last session, else "<rom name>.dsk" beside the ROM or in the disk folder
	void CheckForDiskImage()
	{
		if(_diskChecked) {
			return;
		}
		_diskChecked = true;

		string romPath = _emu->GetRomInfo().RomFile.GetFilePath();
		if(_persistedDiskRom == romPath && !_persistedDiskPath.empty() && _disk.LoadDiskImage(_persistedDiskPath)) {
			MessageManager::Log("[PEC-9588] Re-mounted disk image: " + _persistedDiskPath);
			return;
		}
		string baseName = FolderUtilities::GetFilename(romPath, false);
		vector<string> folders = { FolderUtilities::GetFolderName(romPath) };
		string configured = GetConfiguredDiskFolder();
		if(!configured.empty() && configured != folders[0]) {
			folders.push_back(configured);
		}
		for(string& folder : folders) {
			for(string ext : { ".dsk", ".DSK" }) {
				string diskPath = FolderUtilities::CombinePath(folder, baseName + ext);
				if(ifstream(diskPath, ios::in | ios::binary) && _disk.LoadDiskImage(diskPath)) {
					MessageManager::Log("[PEC-9588] Mounted disk image: " + diskPath);
					return;
				}
			}
		}
	}

	//The last nametable byte the picture fetched, for the bitmap mode
	uint16_t _ntAddr = 0;

	uint8_t _kbdRow = 0;
	uint8_t _kbdColumn = 0;
	uint8_t _kbdLast = 0;

	//The PEC-9388's and PEC-9588's card slots 2 and 3 (see CardSlotSet), and the main ROM's CRC32 -
	//the opened file's, or the main ROM's under a card opened on its own
	CardSlotSet _cardSet;
	bool _hasCardSlots = false;
	uint32_t _mainCrc = 0;
	bool _mainCrcSet = false;

	//The slot of the card in $8000-$FFFF, if any (2 or 3, 0 = none)
	uint8_t _cardSlot = 0;

	NesControlManager* NesControls() { return (NesControlManager*)_console->GetControlManager(); }

	//Gives $8000-$FFFF to a slot card when the $5000 value picks one
	bool MapCard(uint8_t reg)
	{
		uint8_t slot = (reg >> 5) & 0x03;
		if(!(reg & 0x10) || (slot != 1 && slot != 2)) {
			return false;
		}
		vector<uint8_t>& card = _cardSet.Slots[slot - 1].Rom;
		if(_cardSet.Slots[slot - 1].Kind != CardSlots::SlotKind::Card || card.empty()) {
			return false;
		}

		uint32_t banks = (uint32_t)card.size() / 0x8000;
		uint32_t bank = reg & 0x07;
		bank = (banks & (banks - 1)) == 0 ? (bank & (banks - 1)) : std::min(bank, banks - 1);
		SetCpuMemoryMapping(0x8000, 0xFFFF, card.data(), bank * 0x8000, (uint32_t)card.size(), MemoryAccessType::Read);
		_cardSlot = slot + 1;
		return true;
	}

	void MapPrg16k(uint16_t start, uint32_t bank)
	{
		SetCpuMemoryMapping(start, start + 0x3FFF, PrgMemoryType::PrgRom, (bank * 0x4000) & (_prgSize - 1), MemoryAccessType::Read);
	}

	void UpdateState()
	{
		uint8_t reg = _regs[0];
		_cardSlot = 0;
		if(_zecheng) {
			SetCpuMemoryMapping(0x8000, 0xFFFF, PrgMemoryType::PrgRom, ((reg & 0x0F) * 0x8000) & (_prgSize - 1), MemoryAccessType::Read);
		} else if(MapCard(reg)) {
			//The slot card has the whole window
		} else if(reg & 0x10) {
			SetCpuMemoryMapping(0x8000, 0xFFFF, PrgMemoryType::PrgRom, ((reg & 0x07) * 0x8000) & (_prgSize - 1), MemoryAccessType::Read);
		} else if(_is9588) {
			uint8_t bank = (reg & 0x0F) | ((reg & 0x20) >> 1);
			MapPrg16k(0x8000, bank);
			MapPrg16k(0xC000, !(reg & 0x40) ? 0x1F : ((reg & 0x0C) == 0x0C ? 0x1C : 0x1E));
		} else {
			for(uint32_t i = 0; i < 32; i++) {
				uint32_t offset = ((0x107 | (i << 3)) << 10) & (_prgSize - 1);
				SetCpuMemoryMapping(0x8000 + i * 0x400, 0x83FF + i * 0x400, PrgMemoryType::PrgRom, offset, MemoryAccessType::Read);
			}
			if(reg & 0x40) {
				uint32_t bank = (reg & 0x0F) | 0x20 | ((reg & 0x20) >> 1);
				SetCpuMemoryMapping(0x8000, 0x9FFF, PrgMemoryType::PrgRom, (bank * 0x2000) & (_prgSize - 1), MemoryAccessType::Read);
			}
		}

		bool horizontal = (reg & 0x18) == 0x18;
		if(_cardSlot && _is9588) {
			//The 256KB learning card sets bit 3 only for its platform game (vertical); its chess and
			//tank games need horizontal and show garbage or lose their title screen without it
			horizontal = !(reg & 0x08);
		}
		SetMirroringType(horizontal ? MirroringType::Horizontal : MirroringType::Vertical);
		_console->GetPpu()->SetSpriteColorShift(reg & 0x80);
	}

	bool IsBackgroundFetch()
	{
		uint32_t cycle = _console->GetPpu()->GetCurrentCycle();
		return cycle <= 256 || cycle >= 321;
	}

protected:
	uint16_t GetPrgPageSize() override { return 0x2000; }
	uint16_t GetChrPageSize() override { return 0x2000; }
	uint32_t GetChrRamSize() override { return 0x2000; }
	uint32_t GetWorkRamSize() override { return 0x2000; }
	uint32_t GetSaveRamSize() override { return 0; }

	uint16_t RegisterStartAddress() override { return 0x5000; }
	uint16_t RegisterEndAddress() override { return 0x5FFF; }
	bool AllowRegisterRead() override { return true; }
	bool EnableCustomVramRead() override { return true; }

	//No 2C02 "read one dot before vblank" race, as with the other learning machines' clone PPUs.
	//One of the PEC-9588's programs polls $2002 for vblank before every character it prints,
	//with NMIs on, and keeps losing the flag to that race - its banner then takes seconds a letter.
	bool EnablePpuNmiSuppressRace() override { return false; }

	void GetMemoryRanges(MemoryRanges& ranges) override
	{
		BaseMapper::GetMemoryRanges(ranges);
		ranges.AddHandler(MemoryOperation::Write, 0x4016);
		ranges.AddHandler(MemoryOperation::Read, 0x4017);
		if(_tapeAddr == 0x4016) {
			ranges.AddHandler(MemoryOperation::Read, 0x4016);
		}
		ranges.SetAllowOverride();
	}

	void InitMapper() override
	{
		uint32_t crc = _mainCrcSet ? _mainCrc : _romInfo.Hash.PrgCrc32;
		_is9588 = Is9588(crc);
		_zecheng = IsZechengCart(crc);
		_zechengKeyboard = HasZechengKeyboard(crc);
		_hasCardSlots = Is9388(crc) || _is9588;
		if(Is9388(crc)) {
			_console->GetCpu()->SetLxaMagic(0xEE);
		}
		if(_hasCardSlots) {
			_cardSet.Machine = _is9588 ? "pec9588" : "pec9388";
			_cardSet.Classify = _is9588 ? Classify9588 : Classify9388;
			for(int slot : _cardSet.PowerOn()) {
				MessageManager::DisplayMessage("PEC", "The card in slot " + std::to_string(slot + 2) + " could not be read: " + CardSlots::DisplayPath(CardSlots::Remembered.Paths[slot]));
			}
		}

		AddRegisterRange(0x4016, 0x4016, MemoryOperation::Write);
		AddRegisterRange(0x4017, 0x4017, MemoryOperation::Read);

		//The cassette input (see the header; the system card's is the 9588's moved to $4016)
		if(_zechengKeyboard) {
			_tapeAddr = 0x5500;
			_tapeMask = 0x80;
		} else if(crc == 0x8E6B53DA) {
			_tapeAddr = 0x4016;
			_tapeMask = 0x04;
		} else if(_is9588) {
			_tapeAddr = 0x5500;
			_tapeMask = 0x04;
		} else if(Is9388(crc)) {
			_tapeAddr = 0x4016;
			_tapeMask = 0x80;
		} else {
			_tapeAddr = 0x5300;
			_tapeMask = 0x04;
		}
		if(_tapeAddr == 0x4016) {
			AddRegisterRange(0x4016, 0x4016, MemoryOperation::Read);
		}
		_tape.Init(_emu, _console);
		if(!_swapListener) {
			_swapListener.reset(new DiskSwapListener(this));
			_emu->GetNotificationManager()->RegisterNotificationListener(_swapListener);
		}

		if(_is9588) {
			//Floppy writes follow the machine's write-protect setting (NesConfig::FloppyWriteProtected)
			_disk.SetWriteProtectSource(&_console->GetNesConfig().FloppyWriteProtected);
			_diskChecked = false;
		}

		SetCpuMemoryMapping(0x6000, 0x7FFF, 0, PrgMemoryType::WorkRam);
		SelectChrPage(0, 0);
		UpdateState();
	}

	void Reset(bool softReset) override
	{
		BaseMapper::Reset(softReset);
		//RESET leaves a PEC-9388 slot card in: the cards load, show their title and wait, and the
		//button then starts them from their own reset vector (the 128KB card's points into the RAM
		//its loader filled); their way back to the machine is $5000 = 0 and JMP ($FFFC). The
		//PEC-9588 loads nothing and starts its cards from the menu (see the header): RESET is the
		//machine's. The cards chosen since the last reset go in now.
		if(_hasCardSlots) {
			_cardSet.ApplyPending();
		}
		uint8_t keepCard = softReset && _cardSlot != 0 && !_is9588 ? _regs[0] : 0;
		memset(_regs, 0, sizeof(_regs));
		_regs[0] = keepCard;
		_kbdRow = 0;
		_kbdColumn = 0;
		_kbdLast = 0;
		_kbdArmed = false;
		_disk.Reset();
		if(!softReset) {
			_chipStep = 0;
			_chipAnswer = 0;
			_chipBit3 = true;
			_chipBit5 = true;
		}
		UpdateState();
	}

	uint8_t MapperReadVram(uint16_t addr, MemoryOperationType type) override
	{
		if(type == MemoryOperationType::PpuRenderingRead) {
			if(addr >= 0x2000) {
				if((addr & 0x3FF) < 0x3C0) {
					_ntAddr = addr;
				}
			} else if((_regs[0] & 0x80) && IsBackgroundFetch()) {
				addr = ((_ntAddr & 0x200) << 3) | ((_ntAddr & 0x01) << 3) | (addr & 0x0FF7);
			}
		}
		return InternalReadVram(addr);
	}

	//A playing tape's bit joined to the register's own (a stopped tape leaves the line quiet)
	uint8_t WithTape(uint16_t addr, uint8_t value)
	{
		if((addr == _tapeAddr || (_tapeAddr >= 0x5000 && (addr & 0xFF00) == _tapeAddr)) && _tape.GetBit()) {
			value |= _tapeMask;
		}
		return value;
	}

	bool EnableCpuClockHook() override { return true; }

	void ProcessCpuClock() override
	{
		BaseProcessCpuClock();
		_tape.Clock();
	}

	uint8_t ReadRegister(uint16_t addr) override
	{
		if(addr == 0x4016) {
			return WithTape(addr, NesControls()->ReadRam(addr));
		}
		if(_is9588 && (addr & 0xFF00) == 0x5600) {
			CheckForDiskImage();
			return _disk.Read(addr);
		}
		if(addr == 0x4017) {
			Sb2kKeyboard* kbd = NesControls()->GetControlDevice<Sb2kKeyboard>().get();
			if(_zechengKeyboard) {
				return (NesControls()->ReadRam(addr) & ~0x02) | ZechengKeyMatrix::Read(kbd, _kbdRow, _kbdColumn);
			}
			//The PEC-9388 reads its keys in bit 6 (ASL/ASL), the others in bits 1 and 4
			uint8_t key = PecKeyMatrix::Read(kbd, _kbdRow, _kbdColumn) ? 0x52 : 0;
			return (NesControls()->ReadRam(addr) & ~0x52) | key;
		}
		if(_zechengKeyboard && addr == 0x5500) {
			return WithTape(addr, ZechengDip << 4);
		}
		return WithTape(addr, (_console->GetMemoryManager()->GetOpenBus() & 0xD0) | (_chipBit5 ? 0x20 : 0) | (_chipBit3 ? 0x08 : 0) | _chipAnswer);
	}

	void WriteRegister(uint16_t addr, uint8_t value) override
	{
		if(addr == 0x4016) {
			NesControls()->WriteRam(addr, value);
			if(_zechengKeyboard) {
				ZechengKeyMatrix::Write(value, _kbdRow, _kbdColumn, _kbdArmed);
			} else {
				PecKeyMatrix::Write(value, _kbdLast, _kbdRow, _kbdColumn);
			}
			_kbdLast = value;
			return;
		}

		if(_is9588 && (addr & 0xFF00) == 0x5600) {
			CheckForDiskImage();
			_disk.Write(addr, value);
			return;
		}

		switch((addr >> 8) & 0x07) {
			case 4: ChipWrite(value); break;
			case 7: _chipBit5 = true; break;
		}
		_regs[(addr >> 8) & 0x07] = value;
		UpdateState();
	}

	void Serialize(Serializer& s) override
	{
		BaseMapper::Serialize(s);
		SVArray(_regs, 8);
		SV(_ntAddr);
		SV(_disk);
		SV(_tape);
		SV(_kbdRow);
		SV(_kbdColumn);
		SV(_kbdLast);
		SV(_kbdArmed);
		SV(_chipStep);
		SV(_chipAnswer);
		SV(_chipBit3);
		SV(_chipBit5);

		//Which cards the state was made with (0 = no card, or a state from before this was kept)
		uint32_t cardCrcs[2] = { _cardSet.Slots[0].Crc, _cardSet.Slots[1].Crc };
		if(!s.IsSaving()) {
			cardCrcs[0] = cardCrcs[1] = 0;
		}
		SVArray(cardCrcs, 2);
		if(!s.IsSaving()) {
			for(int i = 0; i < 2; i++) {
				if(cardCrcs[i] != 0 && cardCrcs[i] != _cardSet.Slots[i].Crc) {
					MessageManager::DisplayMessage("PEC", "Save state made with a different card in slot " + std::to_string(i + 2));
				}
			}
			UpdateState();
		}
	}

	//The cards known by their CRC32, each with its machine and the slot it goes in when opened on
	//its own. PEC-9388, the slot each was dumped from: two editor cards in slot 2 (the older 96KB,
	//the first three of its four banks, and its 128KB successor), a lesson card and a knowledge card
	//in slot 3 (the knowledge card has no loader header, and no menu entry starts it). PEC-9588: the
	//PB learning card, which runs from either slot.
	struct KnownCard
	{
		uint32_t Crc;
		bool For9588;
		int Slot;
	};
	static constexpr KnownCard KnownCards[] = {
		{ 0xD80550AE, false, 0 }, { 0xB16E4F14, false, 0 }, { 0x875BF4A7, false, 1 }, { 0x2BCD4E88, false, 1 },
		{ 0xE44AC322, true, 0 }
	};
	static constexpr uint32_t T1037Crc = 0xA385B194;

	static const KnownCard* FindCard(uint32_t crc)
	{
		for(const KnownCard& card : KnownCards) {
			if(card.Crc == crc) {
				return &card;
			}
		}
		return nullptr;
	}

	static CardSlots::FileRole Classify(vector<uint8_t>& prg, bool for9588)
	{
		uint32_t crc = CRC32::GetCRC(prg.data(), prg.size());
		if(for9588 ? Is9588(crc) : Is9388(crc)) {
			return CardSlots::FileRole::MainRom;
		}
		const KnownCard* card = FindCard(crc);
		return card && card->For9588 == for9588 ? CardSlots::FileRole::Card : CardSlots::FileRole::None;
	}

	static CardSlots::FileRole Classify9388(vector<uint8_t>& prg, bool& exact)
	{
		exact = true;
		return Classify(prg, false);
	}

	static CardSlots::FileRole Classify9588(vector<uint8_t>& prg, bool& exact)
	{
		exact = true;
		return Classify(prg, true);
	}

	//A card reads in whole 32KB banks: a short one is filled out with $FF (see MapCard)
	static void PadCard(CardSlots::Slot& slot)
	{
		slot.Rom.resize((slot.Rom.size() + 0x7FFF) & ~0x7FFF, 0xFF);
	}

	//An older file's cards: in the ROM's archive, the first other file whose name starts with the
	//slot; else <rom>.slot2.bin / <rom>.slot3.bin next to it
	static void ReadOlderCards(VirtualFile& romFile, CardSlots::Slot slots[2])
	{
		string romPath = romFile.GetFilePath();
		unique_ptr<ArchiveReader> reader = romFile.IsArchive() ? ArchiveReader::GetReader(romPath) : nullptr;
		for(int i = 0; i < 2; i++) {
			string tag = "slot" + std::to_string(i + 2);
			string path;
			if(reader) {
				for(string& file : reader->GetFileList()) {
					string lcName = FolderUtilities::GetFilename(file, true).substr(0, tag.size());
					std::transform(lcName.begin(), lcName.end(), lcName.begin(), [](unsigned char c) { return (char)std::tolower(c); });
					if(file != romFile.GetFileName() && lcName == tag) {
						path = romPath + "\x1" + file;
						break;
					}
				}
			} else {
				path = FolderUtilities::CombinePath(FolderUtilities::GetFolderName(romPath), FolderUtilities::GetFilename(romPath, false) + "." + tag + ".bin");
				if(!ifstream(path, ios::in | ios::binary)) {
					path.clear();
				}
			}
			vector<uint8_t> data;
			if(path.empty() || !CardSlots::ReadPrg(path, data)) {
				continue;
			}
			if(data.size() < 0x8000) {
				MessageManager::Log("[PEC] Slot card smaller than 32KB, ignored: " + CardSlots::DisplayPath(path));
				continue;
			}
			slots[i].Kind = CardSlots::SlotKind::Card;
			slots[i].Crc = CRC32::GetCRC(data.data(), data.size());
			slots[i].Path = path;
			slots[i].Rom = std::move(data);
			MessageManager::Log("[PEC] Slot " + std::to_string(i + 2) + " card: " + CardSlots::DisplayPath(path));
		}
	}

public:
	DongdaPec586()
	{
		_cardSet.Machine = "pec9388";
		_cardSet.Classify = Classify9388;
		_cardSet.Prepare = PadCard;
	}

	struct Layout
	{
		CardSlots::Slot Slots[2];
		string RomPath;
		uint32_t MainCrc = 0;
	};

	enum class AssembleResult { NoSlots, Ready, Failed };

	//A PEC-9388 or PEC-9588 put together before the mapper is built: its main ROM opened is the
	//machine with its card slots empty (or as an older file has them); a card opened goes in its
	//slot on a main ROM from the card's folder, the folder above or Mesen's own - for a PEC-9388
	//card the T1037 if there is one, for a PEC-9588 card the cartridge's. Other PEC files are left
	//as they are.
	static AssembleResult Assemble(VirtualFile& romFile, RomData& romData, Layout& layout)
	{
		uint32_t crc = romData.Info.Hash.PrgCrc32;
		layout.RomPath = romFile.GetFilePath();
		if(Is9388(crc) || Is9588(crc)) {
			layout.MainCrc = crc;
			ReadOlderCards(romFile, layout.Slots);
			return AssembleResult::Ready;
		}
		const KnownCard* card = FindCard(crc);
		if(!card) {
			return AssembleResult::NoSlots;
		}

		vector<uint8_t> mainRom;
		string romFolder = FolderUtilities::GetFolderName(layout.RomPath);
		uint32_t preferred = card->For9588 ? Pec9588CartridgeCrc : T1037Crc;
		for(string& folder : CardSlots::MainRomFolders(romFolder)) {
			CardSlots::FolderScan scan = card->For9588 ? CardSlots::ScanFolder(folder, "pec9588", Classify9588) : CardSlots::ScanFolder(folder, "pec9388", Classify9388);
			string chosen;
			for(string& path : scan.MainRoms) {
				vector<uint8_t> prg;
				if(CardSlots::ReadPrg(path, prg) && (chosen.empty() || CRC32::GetCRC(prg.data(), prg.size()) == preferred)) {
					chosen = path;
					mainRom = std::move(prg);
				}
			}
			if(!mainRom.empty()) {
				MessageManager::Log("[PEC] Main ROM: " + CardSlots::DisplayPath(chosen));
				break;
			}
		}
		if(mainRom.empty()) {
			MessageManager::DisplayMessage("PEC", card->For9588
				? "No PEC-9588 ROM beside the card: " + romFolder
				: "No PEC-9388 main ROM (character card) beside the card: " + romFolder);
			return AssembleResult::Failed;
		}

		CardSlots::Slot& slot = layout.Slots[card->Slot];
		slot.Kind = CardSlots::SlotKind::Card;
		slot.Crc = crc;
		slot.Path = layout.RomPath;
		slot.Rom = romData.PrgRom;
		layout.MainCrc = CRC32::GetCRC(mainRom.data(), mainRom.size());
		romData.PrgRom = std::move(mainRom);
		return AssembleResult::Ready;
	}

	void SetLayout(Layout& layout)
	{
		for(int i = 0; i < 2; i++) {
			_cardSet.Initial[i] = std::move(layout.Slots[i]);
		}
		_cardSet.RomPath = layout.RomPath;
		_mainCrc = layout.MainCrc;
		_mainCrcSet = true;
	}

	vector<string> GetSlotMenu() override
	{
		return _hasCardSlots ? _cardSet.Menu() : vector<string>();
	}

	//A card for a slot from the menu, in at the next reset
	void ChooseSlot(int slot, int choice) override
	{
		if(!_hasCardSlots || slot < 0 || slot > 1) {
			return;
		}
		CardSlots::Slot chosen;
		string error = _cardSet.ReadChoice(choice, chosen);
		if(!error.empty()) {
			MessageManager::DisplayMessage("PEC", error);
			return;
		}
		auto lock = _emu->AcquireLock();
		_cardSet.Choose(slot, std::move(chosen));
		MessageManager::DisplayMessage("PEC", "Slot " + std::to_string(slot + 2) + ": in at the next reset.");
	}

	//The PEC-9588's floppy drive, through the same disk menu as the other learning machines
	bool HasFloppyDrive() { return _is9588; }

	TapeDeck* GetTapeDeck() override { return _tapeAddr ? &_tape : nullptr; }
	void InsertTape(const string& path) { _tape.Insert(path); }

	void SaveBattery() override
	{
		BaseMapper::SaveBattery();
		_disk.SaveDiskImage();
	}

	vector<string> GetDiskFileList()
	{
		string folder = GetConfiguredDiskFolder();
		if(folder.empty()) {
			folder = FolderUtilities::GetFolderName(_emu->GetRomInfo().RomFile.GetFilePath());
		}
		vector<string> files = FolderUtilities::GetFilesInFolder(folder, { ".dsk" }, false);
		std::sort(files.begin(), files.end());
		return files;
	}

	uint32_t GetDiskCount() { return (uint32_t)GetDiskFileList().size(); }

	string GetCurrentDiskFilename() { return _disk.IsDiskInserted() ? _disk.GetDiskFilename() : ""; }

	void EjectDisk()
	{
		auto lock = _emu->AcquireLock();
		if(_disk.IsDiskInserted()) {
			MessageManager::DisplayMessage("PEC-9588", "Disk ejected: " + FolderUtilities::GetFilename(_disk.GetDiskFilename(), true));
			_disk.EjectDisk(); //Saves pending changes first
		}
		_diskChecked = true;
		_persistedDiskRom.clear();
		_persistedDiskPath.clear();
	}

	void InsertDisk(uint32_t index)
	{
		auto lock = _emu->AcquireLock();
		vector<string> disks = GetDiskFileList();
		if(index < disks.size()) {
			if(_disk.LoadDiskImage(disks[index])) {
				_diskChecked = true;
				_persistedDiskRom = _emu->GetRomInfo().RomFile.GetFilePath();
				_persistedDiskPath = disks[index];
				MessageManager::DisplayMessage("PEC-9588", "Disk inserted: " + FolderUtilities::GetFilename(disks[index], true));
			} else {
				MessageManager::DisplayMessage("PEC-9588", "Not a PEC-9588 disk image (35-41 tracks of 14 x 256 bytes): " + FolderUtilities::GetFilename(disks[index], true));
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
			if(disks[i] == _disk.GetDiskFilename()) {
				current = (int)i;
				break;
			}
		}
		InsertDisk((uint32_t)((current + 1) % disks.size()));
	}
};
