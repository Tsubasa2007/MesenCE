#pragma once
#include "pch.h"
#include "Utilities/ISerializable.h"
#include "Utilities/Serializer.h"

//An Apple II Disk II controller with one 5.25" drive, at the level of the bytes that pass the
//data latch ("nibbles") - what the PEC-9588 has (see DongdaPec586). Its sixteen soft switches,
//any access flipping one: 0-7 the stepper's four phases off/on, 8/9 the motor off/on, A/B drive
//1/2, C/D Q6 off/on, E/F Q7 off/on. Q6/Q7 = 0/0 reads the disk through the latch, 1/0 reads the
//write-protect sense in bit 7, x/1 writes: a write with Q6 on loads the latch, and every access
//to C while writing puts the latch's byte on the disk.
//
//The disk image is the disk's sectors, 256 bytes each, in the order the machine's DOS numbers
//them, track after track (Geometry: sectors a track and the DOS's interleave; the track count is
//the image's size). It becomes tracks of nibbles when it goes in - each sector an address field
//(D5 AA 96, volume, track, sector and checksum in 4-and-4, DE AA EB) and a data field (D5 AA AD,
//the 256 bytes in 6-and-2, DE AA EB), as DOS 3.3 lays them out - and sectors again when it is
//saved. The machine's own software writes the tracks, so what it formats or writes goes in as it
//wrote it; a sector it left unreadable keeps the image's old bytes.
//
//Timing is not modelled: each read of the latch with the motor on gives the next nibble (bit 7
//set, as a byte the shift register has finished), each write access stores one. The DOS 3.3
//code waits for bit 7 and needs nothing more, and its check that the drive is spinning - two
//reads of the latch that differ - passes as soon as two neighbouring nibbles differ. With the
//motor off the latch holds still. A track holds Geometry::TrackNibbles - which matters: after
//formatting a track DOS 3.3 looks for the next address field within ~770 nibbles and wants sector
//0, so the gap left after the last sector has to be what a real revolution leaves. A write that
//starts with a long run of sync bytes ($FF) is a format - DOS 3.3's starts each track with 128 of
//them, a sector's write with 5 - and a format on a real disk covers one revolution, its gaps sized
//to it: the rest of the track is erased to sync bytes then, so that no sector from before is left
//between the new ones (the format checks that sector 0 is the first one after its last). Where the
//head finds no disk, or a track past the image's, a running drive reads noise, which the disk code
//takes for an unreadable disk and reports after its retries, instead of waiting for ever.
class AppleDiskII : public ISerializable
{
public:
	struct Geometry
	{
		int Sectors = 16;
		//The physical sector that holds the DOS's sector n
		uint8_t Interleave[16] = { 0x0, 0xD, 0xB, 0x9, 0x7, 0x5, 0x3, 0x1, 0xE, 0xC, 0xA, 0x8, 0x6, 0x4, 0x2, 0xF };
		int MinTracks = 35;
		int MaxTracks = 35;
		//Nibbles a revolution: 6656 at the Apple II's density for 16 sectors
		int TrackNibbles = 6656;
	};

private:
	//The 64 disk bytes of 6-and-2 encoding, for the values 0-63
	static constexpr uint8_t DiskBytes[64] = {
		0x96, 0x97, 0x9A, 0x9B, 0x9D, 0x9E, 0x9F, 0xA6, 0xA7, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB2, 0xB3,
		0xB4, 0xB5, 0xB6, 0xB7, 0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE, 0xBF, 0xCB, 0xCD, 0xCE, 0xCF, 0xD3,
		0xD6, 0xD7, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE5, 0xE6, 0xE7, 0xE9, 0xEA, 0xEB, 0xEC,
		0xED, 0xEE, 0xEF, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF
	};
	static constexpr uint8_t Volume = 254;
	static constexpr int FormatSync = 64;

	Geometry _geometry;
	int _tracks = 0;
	vector<uint8_t> _image;
	vector<uint8_t> _nibbles;
	string _filename;
	bool _dirty = false;
	bool* _writeProtectSource = nullptr;

	bool _q6 = false;
	bool _q7 = false;
	bool _motorOn = false;
	bool _drive2 = false;
	uint8_t _phases = 0;
	uint8_t _halfTrack = 0;
	uint16_t _position = 0;
	uint8_t _latch = 0;
	uint16_t _noise = 0xACE1;
	//The write in progress: where on the track it began, and how many nibbles it has put down,
	//sync bytes only so far (up to FormatSync)
	uint16_t _writeStart = 0;
	uint16_t _writeCount = 0;
	bool _writeAllSync = false;

	int LogicalSector(int physical)
	{
		for(int i = 0; i < _geometry.Sectors; i++) {
			if(_geometry.Interleave[i] == physical) {
				return i;
			}
		}
		return physical;
	}

	static void Put44(vector<uint8_t>& out, uint8_t value)
	{
		out.push_back((value >> 1) | 0xAA);
		out.push_back(value | 0xAA);
	}

	static uint8_t Get44(uint8_t a, uint8_t b)
	{
		return ((a << 1) | 0x01) & b;
	}

	//A sector's 256 bytes as the 343 nibbles of a data field, in DOS 3.3's order: the 86 bytes of
	//the low two bits (byte n's, swapped, in byte 85 - n % 86 at bit 2 * (n / 86); that byte 85
	//first), the 256 high six bits, a checksum - each the XOR of its value and the last
	static void Encode62(const uint8_t* data, vector<uint8_t>& out)
	{
		uint8_t twos[86] = {};
		for(int i = 0; i < 256; i++) {
			uint8_t pair = ((data[i] & 0x01) << 1) | ((data[i] & 0x02) >> 1);
			twos[85 - i % 86] |= pair << ((i / 86) * 2);
		}
		uint8_t last = 0;
		for(int i = 85; i >= 0; i--) {
			out.push_back(DiskBytes[twos[i] ^ last]);
			last = twos[i];
		}
		for(int i = 0; i < 256; i++) {
			uint8_t top = data[i] >> 2;
			out.push_back(DiskBytes[top ^ last]);
			last = top;
		}
		out.push_back(DiskBytes[last]);
	}

	//The 343 nibbles at a track position back into 256 bytes; false when one is not a disk byte
	//or the checksum is wrong
	bool Decode62(const uint8_t* track, int pos, uint8_t* data)
	{
		int8_t values[256];
		memset(values, -1, sizeof(values));
		for(int i = 0; i < 64; i++) {
			values[DiskBytes[i]] = (int8_t)i;
		}

		uint8_t twos[86];
		uint8_t last = 0;
		for(int i = 85; i >= 0; i--) {
			int8_t v = values[track[pos++ % _geometry.TrackNibbles]];
			if(v < 0) {
				return false;
			}
			twos[i] = (uint8_t)v ^ last;
			last = twos[i];
		}
		for(int i = 0; i < 256; i++) {
			int8_t v = values[track[pos++ % _geometry.TrackNibbles]];
			if(v < 0) {
				return false;
			}
			last = (uint8_t)v ^ last;
			data[i] = last << 2;
		}
		int8_t sum = values[track[pos % _geometry.TrackNibbles]];
		if(sum < 0 || (uint8_t)sum != last) {
			return false;
		}
		for(int i = 0; i < 256; i++) {
			uint8_t pair = (twos[85 - i % 86] >> ((i / 86) * 2)) & 0x03;
			data[i] |= ((pair & 0x01) << 1) | ((pair & 0x02) >> 1);
		}
		return true;
	}

	void BuildTracks()
	{
		_nibbles.assign((size_t)_geometry.MaxTracks * _geometry.TrackNibbles, 0x00);
		for(int t = 0; t < _tracks; t++) {
			vector<uint8_t> out;
			out.insert(out.end(), 48, 0xFF);
			for(int p = 0; p < _geometry.Sectors; p++) {
				out.insert(out.end(), { 0xD5, 0xAA, 0x96 });
				Put44(out, Volume);
				Put44(out, (uint8_t)t);
				Put44(out, (uint8_t)p);
				Put44(out, Volume ^ (uint8_t)t ^ (uint8_t)p);
				out.insert(out.end(), { 0xDE, 0xAA, 0xEB });
				out.insert(out.end(), 6, 0xFF);
				out.insert(out.end(), { 0xD5, 0xAA, 0xAD });
				Encode62(&_image[((size_t)t * _geometry.Sectors + LogicalSector(p)) * 256], out);
				out.insert(out.end(), { 0xDE, 0xAA, 0xEB });
				out.insert(out.end(), 27, 0xFF);
			}
			out.resize(_geometry.TrackNibbles, 0xFF);
			std::copy(out.begin(), out.end(), _nibbles.begin() + (size_t)t * _geometry.TrackNibbles);
		}
	}

	//The sectors the tracks hold now, into the image: each address field found (prologue, a
	//checksum that matches) and the data field after it within the next 64 nibbles
	void ReadBackTracks()
	{
		for(int t = 0; t < _tracks; t++) {
			const uint8_t* track = &_nibbles[(size_t)t * _geometry.TrackNibbles];
			for(int i = 0; i < _geometry.TrackNibbles; i++) {
				if(track[i] != 0xD5 || track[(i + 1) % _geometry.TrackNibbles] != 0xAA || track[(i + 2) % _geometry.TrackNibbles] != 0x96) {
					continue;
				}
				uint8_t f[8];
				for(int k = 0; k < 8; k++) {
					f[k] = track[(i + 3 + k) % _geometry.TrackNibbles];
				}
				uint8_t vol = Get44(f[0], f[1]), trk = Get44(f[2], f[3]), sec = Get44(f[4], f[5]), sum = Get44(f[6], f[7]);
				if((vol ^ trk ^ sec) != sum || trk != t || sec >= _geometry.Sectors) {
					continue;
				}
				for(int j = i + 11; j < i + 11 + 64; j++) {
					if(track[j % _geometry.TrackNibbles] == 0xD5 && track[(j + 1) % _geometry.TrackNibbles] == 0xAA && track[(j + 2) % _geometry.TrackNibbles] == 0xAD) {
						uint8_t data[256];
						if(Decode62(track, (j + 3) % _geometry.TrackNibbles, data)) {
							memcpy(&_image[((size_t)t * _geometry.Sectors + LogicalSector(sec)) * 256], data, 256);
						}
						break;
					}
				}
			}
		}
	}

	bool IsWriteProtected() { return _writeProtectSource && *_writeProtectSource; }
	bool HasDisk() { return !_nibbles.empty() && !_drive2; }

	void Step(int phase)
	{
		//A phase magnet next to the one the head sits at pulls it half a track that way
		int at = _halfTrack & 0x03;
		if(phase == ((at + 1) & 0x03) && _halfTrack < _geometry.MaxTracks * 2 - 2) {
			_halfTrack++;
		} else if(phase == ((at + 3) & 0x03) && _halfTrack > 0) {
			_halfTrack--;
		}
	}

	uint8_t* TrackData() { return &_nibbles[(size_t)(_halfTrack >> 1) * _geometry.TrackNibbles]; }

	void EndWrite()
	{
		_writeCount = 0;
	}

	//The access to C: one nibble through the latch, read or written
	void Shift()
	{
		if(!_motorOn) {
			return;
		}
		uint8_t* track = HasDisk() ? TrackData() : nullptr;
		if(_q7) {
			if(track && !IsWriteProtected()) {
				if(_writeCount == 0) {
					_writeStart = _position;
					_writeAllSync = true;
				}
				if(_writeCount < _geometry.TrackNibbles) {
					_writeCount++;
				}
				track[_position] = _latch;
				_position = (_position + 1) % _geometry.TrackNibbles;
				_dirty = true;
				_writeAllSync = _writeAllSync && _latch == 0xFF;
				if(_writeAllSync && _writeCount == FormatSync) {
					//A format: the rest of the track goes
					for(uint16_t p = _position; p != _writeStart; p = (p + 1) % _geometry.TrackNibbles) {
						track[p] = 0xFF;
					}
				}
			}
			return;
		}
		uint8_t value = track ? track[_position] : 0;
		if(track) {
			_position = (_position + 1) % _geometry.TrackNibbles;
		}
		if(value & 0x80) {
			_latch = value;
		} else {
			//No flux there: noise with bit 7 set, as the read amplifier makes of it
			for(int i = 0; i < 8; i++) {
				_noise = (_noise >> 1) ^ (-(int16_t)(_noise & 1) & 0xB400);
			}
			_latch = (uint8_t)_noise | 0x80;
		}
	}

	void Access(uint8_t sw)
	{
		if(sw < 8) {
			int phase = sw >> 1;
			if(sw & 0x01) {
				_phases |= 1 << phase;
				Step(phase);
			} else {
				_phases &= ~(1 << phase);
			}
			return;
		}
		switch(sw) {
			case 0x8:
				if(_motorOn) {
					_motorOn = false;
					EndWrite();
					SaveDiskImage();
				}
				break;
			case 0x9: _motorOn = true; break;
			case 0xA: _drive2 = false; break;
			case 0xB: _drive2 = true; break;
			case 0xC: _q6 = false; Shift(); break;
			case 0xD: _q6 = true; break;
			case 0xE:
				if(_q7) {
					EndWrite();
				}
				_q7 = false;
				break;
			case 0xF: _q7 = true; break;
		}
	}

public:
	AppleDiskII(const Geometry& geometry) : _geometry(geometry) {}

	//The machine's write-protect setting (NesConfig::FloppyWriteProtected), read at each access
	void SetWriteProtectSource(bool* source) { _writeProtectSource = source; }

	bool IsDiskInserted() { return !_nibbles.empty(); }
	bool IsDirty() { return _dirty; }
	string GetDiskFilename() { return _filename; }

	//An image's track count from its size, or 0 when it is not one of this geometry's
	int TrackCount(size_t size)
	{
		size_t trackSize = (size_t)_geometry.Sectors * 256;
		if(size % trackSize != 0) {
			return 0;
		}
		int tracks = (int)(size / trackSize);
		return tracks >= _geometry.MinTracks && tracks <= _geometry.MaxTracks ? tracks : 0;
	}

	void Reset()
	{
		_q6 = _q7 = _motorOn = _drive2 = false;
		_phases = 0;
		_latch = 0;
		_writeCount = 0;
	}

	bool LoadDiskImage(const string& filename)
	{
		ifstream file(filename, ios::in | ios::binary);
		if(!file) {
			return false;
		}
		file.seekg(0, ios::end);
		size_t size = (size_t)file.tellg();
		file.seekg(0, ios::beg);
		int tracks = TrackCount(size);
		if(tracks == 0) {
			return false;
		}
		SaveDiskImage();
		_image.resize(size);
		file.read((char*)_image.data(), size);
		_tracks = tracks;
		BuildTracks();
		_filename = filename;
		_dirty = false;
		return true;
	}

	void SaveDiskImage()
	{
		if(!_dirty || _nibbles.empty() || _filename.empty()) {
			return;
		}
		ReadBackTracks();
		ofstream file(_filename, ios::out | ios::binary);
		if(file) {
			file.write((char*)_image.data(), _image.size());
			_dirty = false;
		}
	}

	void EjectDisk()
	{
		SaveDiskImage();
		_nibbles.clear();
		_image.clear();
		_filename.clear();
		_tracks = 0;
		_dirty = false;
	}

	uint8_t Read(uint16_t addr)
	{
		Access(addr & 0x0F);
		if((addr & 0x01) == 0) {
			//The even switches put the latch on the bus - the write-protect sense in bit 7 while
			//Q6 is on and Q7 off
			if(_q6 && !_q7) {
				return (IsWriteProtected() && HasDisk()) ? 0x80 : 0x00;
			}
			return _latch;
		}
		return 0;
	}

	void Write(uint16_t addr, uint8_t value)
	{
		uint8_t sw = addr & 0x0F;
		Access(sw);
		if(_q7 && _q6 && (sw == 0x0D || sw == 0x0F)) {
			_latch = value;
		}
	}

	void Serialize(Serializer& s) override
	{
		SV(_q6); SV(_q7); SV(_motorOn); SV(_drive2); SV(_phases); SV(_halfTrack);
		SV(_position); SV(_latch); SV(_noise); SV(_writeStart); SV(_writeCount); SV(_writeAllSync);
		if(!s.IsSaving()) {
			_position %= _geometry.TrackNibbles;
			_writeStart %= _geometry.TrackNibbles;
		}
	}
};
