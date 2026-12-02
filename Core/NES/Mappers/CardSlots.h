#pragma once
#include "pch.h"
#include <functional>
#include <mutex>
#include <unordered_map>
#include "Shared/MessageManager.h"
#include "Utilities/ArchiveReader.h"
#include "Utilities/CRC32.h"
#include "Utilities/FolderUtilities.h"
#include "Utilities/VirtualFile.h"

//Cards in slots, for the machines whose software comes on cards and whose dumps are one chip to a
//file - the 八通 BT-686 and the Pyramid PEC-9388 and PEC-9588. The file opened is the machine's
//main ROM (its slots empty) or a card (in its slot, on a main ROM found beside it); the Game menu
//fills the slots from the compatible cards in the same folder, each change taking effect at the
//next reset, as swapping a card waits for the machine to be switched off.
//
//What a file is to a machine is the machine's to say (a Classifier); everything else - reading a
//card's file, finding cards and main ROMs in a folder by their contents, the slots' contents
//before and after the next reset, and keeping them over a power cycle - is here.
class CardSlots
{
public:
	enum class SlotKind : uint8_t { Empty, RamCard, Card };

	struct Slot
	{
		SlotKind Kind = SlotKind::Empty;
		//The card's file - a path, or an archive's path and the file in it as VirtualFile has them
		string Path;
		vector<uint8_t> Rom;
		//The card's CRC32 as read, before a machine pads it (see CardSlotSet::Prepare)
		uint32_t Crc = 0;
	};

	enum class FileRole { None, MainRom, Card };
	//What a file's PRG is to a machine. For a card it may cut the card out of the PRG (an older image
	//that holds the main ROM too), and says in exact whether the file held the card alone.
	using Classifier = std::function<FileRole(vector<uint8_t>& prg, bool& exact)>;

	struct FoundCard
	{
		string Path;
		string Name;
		uint32_t Crc = 0;
	};

	struct FolderScan
	{
		size_t FileCount = 0;
		vector<FoundCard> Cards;
		vector<string> MainRoms;
	};

	//Paths as the same file, whichever way the slashes and letters' case came
	static string PathKey(string path)
	{
		std::replace(path.begin(), path.end(), '/', '\\');
		std::transform(path.begin(), path.end(), path.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		return path;
	}

	//An archive entry's path for a message
	static string DisplayPath(string path)
	{
		std::replace(path.begin(), path.end(), '\x1', '|');
		return path;
	}

	//An iNES file's PRG part; anything else is taken as a bare dump
	static bool StripHeader(vector<uint8_t>& data)
	{
		if(data.size() >= 16 && memcmp(data.data(), "NES\x1A", 4) == 0) {
			size_t start = 16 + ((data[6] & 0x04) ? 512 : 0);
			size_t prgSize = (size_t)data[4] * 0x4000;
			if((data[7] & 0x0C) == 0x08) {
				prgSize += (size_t)(data[9] & 0x0F) << 22;
			}
			if(start + prgSize > data.size()) {
				return false;
			}
			data = vector<uint8_t>(data.begin() + start, data.begin() + start + prgSize);
		}
		return true;
	}

	//The PRG of a file, which may be inside an archive (path\x1file, as VirtualFile has it, or the
	//archive's first ROM file)
	static bool ReadPrg(const string& path, vector<uint8_t>& data)
	{
		data.clear();
		if(path.find('\x1') == string::npos) {
			if(unique_ptr<ArchiveReader> reader = ArchiveReader::GetReader(path)) {
				vector<string> files = reader->GetFileList({ ".nes", ".bin", ".unf" });
				if(files.empty() || !reader->ExtractFile(files[0], data)) {
					return false;
				}
				return StripHeader(data);
			}
		}
		VirtualFile file(path);
		if(!file.IsValid() || !file.ReadFile(data)) {
			return false;
		}
		return StripHeader(data);
	}

	//A machine's cards and main ROMs in a folder, by their contents: every ROM file and archive in
	//it, an archive's ROM files each, files over 4MB left out (a card is at most a couple of MB).
	//One entry per card, a file holding the card alone before an older image that also holds it.
	//Kept until the folder's file count changes.
	static FolderScan ScanFolder(const string& folder, const string& machine, const Classifier& classify)
	{
		vector<string> files = FolderUtilities::GetFilesInFolder(folder, { ".nes", ".zip", ".7z", ".bin", ".unf" }, false);
		std::sort(files.begin(), files.end());
		string key = PathKey(folder) + "|" + machine;
		{
			auto lock = std::lock_guard<std::mutex>(_scanLock);
			auto it = _scans.find(key);
			if(it != _scans.end() && it->second.FileCount == files.size()) {
				return it->second;
			}
		}

		FolderScan scan;
		scan.FileCount = files.size();
		std::unordered_map<uint32_t, size_t> byCrc;
		vector<bool> exactFile;
		for(string& file : files) {
			ifstream test(file, ios::in | ios::binary | ios::ate);
			if(!test || (size_t)test.tellg() > 0x400000) {
				continue;
			}
			test.close();

			vector<string> entries;
			if(unique_ptr<ArchiveReader> reader = ArchiveReader::GetReader(file)) {
				for(string& inner : reader->GetFileList({ ".nes", ".bin", ".unf" })) {
					entries.push_back(file + "\x1" + inner);
				}
			} else {
				entries.push_back(file);
			}
			for(string& entry : entries) {
				vector<uint8_t> prg;
				if(!ReadPrg(entry, prg)) {
					continue;
				}
				bool exact = true;
				FileRole role = classify(prg, exact);
				if(role == FileRole::MainRom) {
					scan.MainRoms.push_back(entry);
				} else if(role == FileRole::Card && !prg.empty()) {
					uint32_t crc = CRC32::GetCRC(prg.data(), prg.size());
					FoundCard card = { entry, FolderUtilities::GetFilename(file, false), crc };
					auto found = byCrc.find(crc);
					if(found == byCrc.end()) {
						byCrc[crc] = scan.Cards.size();
						scan.Cards.push_back(card);
						exactFile.push_back(exact);
					} else if(exact && !exactFile[found->second]) {
						scan.Cards[found->second] = card;
						exactFile[found->second] = true;
					}
				}
			}
		}

		auto lock = std::lock_guard<std::mutex>(_scanLock);
		_scans[key] = scan;
		return scan;
	}

	//Where a card opened on its own looks for its machine's main ROM: the card's folder, the folder
	//above it (cards kept in a subfolder such as Others\), then Mesen's own
	static vector<string> MainRomFolders(const string& romFolder)
	{
		vector<string> folders = { romFolder };
		string trimmed = romFolder;
		while(!trimmed.empty() && (trimmed.back() == '/' || trimmed.back() == '\\')) {
			trimmed.pop_back();
		}
		string parent = FolderUtilities::GetFolderName(trimmed);
		for(string folder : { parent, FolderUtilities::GetHomeFolder() }) {
			bool known = folder.empty();
			for(string& f : folders) {
				known = known || PathKey(f) == PathKey(folder);
			}
			if(!known) {
				folders.push_back(folder);
			}
		}
		return folders;
	}

	//What was in the slots, kept over a power cycle (which builds the mapper anew), scoped to the
	//file the machine was opened from - and how the test runner fills them before power-on. No
	//member initializers: gcc and clang refuse them in a nested type used inside its enclosing
	//class, and the one instance is static, so it starts zeroed (slots empty, nothing kept) anyway.
	struct Memory
	{
		string RomKey;
		SlotKind Kinds[2];
		string Paths[2];
		//A slot left as the opened file has it
		bool Keep[2];
	};
	inline static Memory Remembered;

	//For the test runner: "empty", "ram", a card's file, or "" for what the file has
	static void Preset(const string& romPath, const string& slot2, const string& slot3)
	{
		Remembered.RomKey = PathKey(romPath);
		const string* specs[2] = { &slot2, &slot3 };
		for(int i = 0; i < 2; i++) {
			const string& spec = *specs[i];
			Remembered.Keep[i] = spec.empty();
			Remembered.Kinds[i] = spec == "empty" ? SlotKind::Empty : (spec == "ram" ? SlotKind::RamCard : SlotKind::Card);
			Remembered.Paths[i] = Remembered.Kinds[i] == SlotKind::Card ? spec : string();
		}
	}

private:
	inline static std::mutex _scanLock;
	inline static std::unordered_map<string, FolderScan> _scans;
};

//A machine's two choosable slots (numbered 2 and 3 on both machines): their contents now and after
//the next reset, the cards the menu offers, and the power-cycle memory
class CardSlotSet
{
public:
	using Slot = CardSlots::Slot;
	using Kind = CardSlots::SlotKind;

	Slot Slots[2];
	Slot Pending[2];
	bool HasPending[2] = {};
	//The slots as the opened file has them, for a first power-on
	Slot Initial[2];
	//The file the machine was opened from - the emulator has it only once the mapper is built
	string RomPath;
	//The machine's name for the folder scan's cache and the menu ("bt686", "pec9388", "pec9588")
	string Machine;
	bool OffersRamCard = false;
	CardSlots::Classifier Classify;
	//Whatever the machine does to a card once read (the PEC-9388 pads it to whole 32KB banks)
	std::function<void(Slot&)> Prepare;

	CardSlots::FolderScan Scan() const
	{
		return CardSlots::ScanFolder(FolderUtilities::GetFolderName(RomPath), Machine, Classify);
	}

	//Fills a slot from a card's file: false (and the slot empty) if it is not a card for this machine
	bool Load(Slot& slot, Kind kind, const string& path) const
	{
		slot = Slot();
		if(kind == Kind::Card) {
			vector<uint8_t> prg;
			bool exact = true;
			if(!CardSlots::ReadPrg(path, prg) || Classify(prg, exact) != CardSlots::FileRole::Card || prg.empty()) {
				return false;
			}
			slot.Crc = CRC32::GetCRC(prg.data(), prg.size());
			slot.Rom = std::move(prg);
			slot.Path = path;
			if(Prepare) {
				Prepare(slot);
			}
		} else if(kind == Kind::RamCard && !OffersRamCard) {
			return false;
		}
		slot.Kind = kind;
		return true;
	}

	//At power-on: what the slots held before a power cycle of the same file, else the file's own.
	//Returns the slots whose remembered card could not be read.
	vector<int> PowerOn()
	{
		vector<int> failed;
		string romKey = CardSlots::PathKey(RomPath);
		for(int i = 0; i < 2; i++) {
			HasPending[i] = false;
			Pending[i] = Slot();
			if(CardSlots::Remembered.RomKey == romKey && !CardSlots::Remembered.Keep[i]) {
				if(!Load(Slots[i], CardSlots::Remembered.Kinds[i], CardSlots::Remembered.Paths[i])) {
					failed.push_back(i);
				}
			} else {
				Slots[i] = std::move(Initial[i]);
				if(Prepare && Slots[i].Kind == Kind::Card) {
					Prepare(Slots[i]);
				}
			}
		}
		Remember();
		return failed;
	}

	//At reset: the cards chosen since the last one go in
	void ApplyPending()
	{
		for(int i = 0; i < 2; i++) {
			if(HasPending[i]) {
				Slots[i] = std::move(Pending[i]);
				Pending[i] = Slot();
				HasPending[i] = false;
			}
		}
		Remember();
	}

	//What the slots will hold after the next reset - a power cycle is one too, and it builds the
	//machine anew from this memory, so a choice not yet put in has to be in it
	void Remember() const
	{
		CardSlots::Remembered.RomKey = CardSlots::PathKey(RomPath);
		for(int i = 0; i < 2; i++) {
			const Slot& next = HasPending[i] ? Pending[i] : Slots[i];
			CardSlots::Remembered.Kinds[i] = next.Kind;
			CardSlots::Remembered.Paths[i] = next.Path;
			CardSlots::Remembered.Keep[i] = false;
		}
	}

	//For the Game menu: the machine's name; each slot's content now and after the next reset as a
	//choice - -2 empty, -1 the RAM card, else a card's index (-3 a card from elsewhere) - with its
	//name, "<now>|<name>|<next>|<name>"; then the cards' names
	vector<string> Menu() const
	{
		CardSlots::FolderScan scan = Scan();
		auto describe = [&](const Slot& slot) {
			if(slot.Kind == Kind::Empty) {
				return string("-2|");
			} else if(slot.Kind == Kind::RamCard) {
				return string("-1|");
			}
			for(size_t i = 0; i < scan.Cards.size(); i++) {
				if(scan.Cards[i].Crc == slot.Crc) {
					return std::to_string(i) + "|" + scan.Cards[i].Name;
				}
			}
			return "-3|" + FolderUtilities::GetFilename(slot.Path.substr(0, slot.Path.find('\x1')), false);
		};
		vector<string> out = { Machine };
		for(int i = 0; i < 2; i++) {
			out.push_back(describe(Slots[i]) + "|" + describe(HasPending[i] ? Pending[i] : Slots[i]));
		}
		for(const CardSlots::FoundCard& card : scan.Cards) {
			out.push_back(card.Name);
		}
		return out;
	}

	//A slot's next content from a menu choice (as Menu has it), read from its file. Empty on error.
	string ReadChoice(int choice, Slot& chosen) const
	{
		chosen = Slot();
		if(choice == -1) {
			if(!OffersRamCard) {
				return "This machine has no RAM card.";
			}
			chosen.Kind = Kind::RamCard;
		} else if(choice >= 0) {
			CardSlots::FolderScan scan = Scan();
			if(choice >= (int)scan.Cards.size() || !Load(chosen, Kind::Card, scan.Cards[choice].Path)) {
				return "The card could not be read.";
			}
		}
		return "";
	}

	//...and put in for the next reset (the caller holds the emulator's lock). There is one RAM card:
	//putting it in one slot takes it out of the other.
	void Choose(int slot, Slot&& chosen)
	{
		int other = 1 - slot;
		if(chosen.Kind == Kind::RamCard && (HasPending[other] ? Pending[other] : Slots[other]).Kind == Kind::RamCard) {
			Pending[other] = Slot();
			HasPending[other] = true;
		}
		Pending[slot] = std::move(chosen);
		HasPending[slot] = true;
		Remember();
	}
};

//A mapper whose slots the Game menu fills (see CardSlotSet)
class ICardSlotMachine
{
public:
	virtual ~ICardSlotMachine() = default;
	virtual vector<string> GetSlotMenu() = 0;
	virtual void ChooseSlot(int slot, int choice) = 0;
};
