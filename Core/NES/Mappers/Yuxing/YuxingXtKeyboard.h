#pragma once
#include "pch.h"
#include "NES/NesConsole.h"
#include "NES/Input/Sb2kKeyboard.h"
#include "Shared/BaseControlManager.h"
#include "Utilities/Serializer.h"

//The PC/XT keyboard of the YuXing V5.0 and the V4.0C, on $4016/$4017 - both BIOSes carry the
//same read routine, byte for byte. Ported from the reference emulator's EXPAD_XT_Keyboard,
//whose author notes the protocol was reconstructed from the BIOS rather than from the
//hardware - so it is transcribed here rather than tidied, and the members keep its names so the
//two can be compared line by line.
//
//The BIOS writes a command to $4016 to say which half of the scan code it wants
//($05 = high nibble, $07 = low nibble, $06 = idle/clear), reads $4016 bit 1 back as
//the handshake ("both halves have been asked for"), and takes the nibble itself off
//$4017 in an inverted, shifted form.
//
//It lives in the mapper rather than in a control device of its own because the YuXing mappers
//already own these two addresses; the key states come from Sb2kKeyboard, which reports the same
//scan-code set 1 that an XT keyboard sends.
class YuxingXtKeyboard
{
private:
	bool _xtOut = false;
	bool _xtEnabled = false;
	bool _xtLsb = false;
	bool _xtMsb = false;
	bool _xtB1 = false;
	bool _xtB2 = false;
	uint8_t _xtScan = 0;
	uint8_t _xtScanPrev = 0;

public:
	void Reset()
	{
		_xtOut = false;
		_xtEnabled = false;
		_xtLsb = false;
		_xtMsb = false;
		_xtB1 = false;
		_xtB2 = false;
		_xtScan = 0;
		_xtScanPrev = 0;
	}

	//Sample the keyboard once a frame, exactly as the reference emulator's Sync() does.
	void Sync(NesConsole* console)
	{
		shared_ptr<Sb2kKeyboard> keyboard = console->GetControlManager()->GetControlDevice<Sb2kKeyboard>();

		_xtEnabled = false;
		_xtScanPrev = _xtScan;

		if(keyboard) {
			//The reference sweeps DirectInput's key array in order and stops at the first key
			//it finds held. DirectInput's indices are the scan codes themselves, so walking
			//the codes in ascending order visits the keys in the same order it does - which
			//matters because only one key is ever reported, and this decides which one wins.
			int32_t bestCode = -1;
			for(uint8_t i = 0; i < Sb2kKeyboard::KeyCount; i++) {
				if(keyboard->IsPressed(i)) {
					uint8_t code = Sb2kKeyboard::GetScanCode(i);
					if(bestCode < 0 || code < bestCode) {
						bestCode = code;
					}
				}
			}

			if(bestCode >= 0) {
				//Bit 7 is the break flag on this bus, so an extended key reports as the
				//unextended one it shares a code with - the arrow keys arrive as the numpad
				//keys, which is what an XT keyboard has instead of them.
				_xtScan = (uint8_t)(bestCode & 0x7F);
				_xtEnabled = true;
			}
		}

		if(!_xtEnabled) {
			//Nothing held: send the break code for whatever was last down
			_xtScan = (uint8_t)(_xtScanPrev | 0x80);
			_xtEnabled = true;
		}

		if(_xtScanPrev & 0x80) {
			//The break code was already sent last frame - send nothing until something
			//changes, so a release is reported once rather than held forever
			_xtEnabled = false;
		}
	}

	//$4016 bit 1: set once the BIOS has asked for both halves of the scan code
	uint8_t Read4016()
	{
		return (_xtB1 && _xtB2) ? 0x02 : 0x00;
	}

	//$4017: the requested nibble, inverted and shifted, with bit 4 carrying the nibble's
	//top bit
	uint8_t Read4017()
	{
		if(!_xtEnabled) {
			return 0;
		}

		if(_xtMsb) {
			uint8_t high = _xtScan & 0xF0;
			return (uint8_t)(((high ^ 0xFF) >> 3) & (high > 0x70 ? 0x0F : 0x1F));
		}

		if(_xtLsb) {
			uint8_t low = _xtScan & 0x0F;
			return (uint8_t)((((low ^ 0xFF) << 1) & 0x0F) | (low > 7 ? 0x00 : 0x10));
		}

		return 0;
	}

	//$4016 commands. Only $05/$06/$07 mean anything; the BIOS writes the others while
	//strobing the joypad and the reference ignores them there too.
	void Write4016(uint8_t value)
	{
		switch(value) {
			case 0x05:
				_xtOut = !_xtOut;
				_xtMsb = true;
				_xtLsb = false;
				_xtB1 = true;
				break;

			case 0x06:
				_xtOut = false;
				_xtMsb = false;
				_xtLsb = false;
				_xtB1 = false;
				_xtB2 = false;
				break;

			case 0x07:
				_xtOut = !_xtOut;
				_xtMsb = false;
				_xtLsb = true;
				_xtB2 = true;
				break;
		}
	}

	uint8_t Read(uint16_t addr) { return addr == 0x4016 ? Read4016() : Read4017(); }

	//Called by the mapper's own Serialize, so the fields keep the names they had there
	void Serialize(Serializer& s)
	{
		SV(_xtOut); SV(_xtEnabled); SV(_xtLsb); SV(_xtMsb); SV(_xtB1); SV(_xtB2);
		SV(_xtScan); SV(_xtScanPrev);
	}
};
