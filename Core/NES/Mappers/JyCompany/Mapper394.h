#pragma once
#include "pch.h"
#include "NES/Mappers/JyCompany/JyCompany.h"

//NES 2.0 mapper 394: Realtec HSK007 multicart (e.g. "Golden Card 7-in-1").
//One board, three personalities picked by $5xx9: BNROM-style 32 KiB PRG, an MMC3 clone,
//or the J.Y. Company ASIC (mapper 90/209/211), all inside a 256 KiB outer bank.
//  $5xx9 (A3 set): ...J MOcb  J=J.Y. ASIC, M=MMC3 (else 32 KiB PRG), O/b=PRG+CHR A19/A18
//                  (submapper 1: c=CHR A18, b=PRG A18 only)
//  $5xxB (A3 set): Cc.p PBB.  C=CHR A17 from the MMC3 (else c), P=PRG A17 from the MMC3 (else p),
//                  BB=32 KiB bank in the 32 KiB mode
//Power-on and reset: $5xx9=$0F, $5xxB=$90 (MMC3, last 256 KiB).
class Mapper394 : public JyCompany
{
private:
	uint8_t _outerRegs[4] = {};

	uint8_t _mmc3Index = 0;
	uint8_t _mmc3Regs[8] = {};
	uint8_t _mmc3Reg8000 = 0;
	uint8_t _mmc3RegA000 = 0;
	uint8_t _mmc3RegA001 = 0;
	uint8_t _mmc3IrqReloadValue = 0;
	uint8_t _mmc3IrqCounter = 0;
	bool _mmc3IrqReload = false;
	bool _mmc3IrqEnabled = false;
	uint64_t _a12LowClock = 0;

	bool IsJyMode() { return (_outerRegs[1] & 0x10) != 0; }

	uint16_t GetPrgOr()
	{
		return ((_outerRegs[3] << 1) & 0x10) | ((_outerRegs[1] << 5) & 0x60);
	}

	uint16_t GetChrOr()
	{
		if(_romInfo.SubMapperID == 1) {
			return ((_outerRegs[3] << 1) & 0x80) | ((_outerRegs[1] << 8) & 0x200) | ((_outerRegs[1] << 6) & 0x100);
		}
		return ((_outerRegs[3] << 1) & 0x80) | ((_outerRegs[1] << 8) & 0x300);
	}

	void ResetOuterBank()
	{
		memset(_outerRegs, 0, sizeof(_outerRegs));
		_outerRegs[1] = 0x0F;
		_outerRegs[3] = 0x90;
	}

	void ResetMmc3()
	{
		_mmc3Index = 0;
		memset(_mmc3Regs, 0, sizeof(_mmc3Regs));
		_mmc3Reg8000 = 0;
		_mmc3RegA000 = 0;
		_mmc3RegA001 = 0;
		_mmc3IrqReloadValue = 0;
		_mmc3IrqCounter = 0;
		_mmc3IrqReload = false;
		_mmc3IrqEnabled = false;
		_a12LowClock = 0;
	}

	void UpdateMmc3State()
	{
		uint16_t prgAnd = (_outerRegs[3] & 0x10) ? 0x1F : 0x0F;
		uint16_t chrAnd = (_outerRegs[3] & 0x80) ? 0xFF : 0x7F;
		uint16_t prgOr = GetPrgOr();
		uint16_t chrOr = GetChrOr();

		if(_outerRegs[1] & 0x08) {
			uint8_t banks[4] = { _mmc3Regs[6], _mmc3Regs[7], 0xFE, 0xFF };
			if(_mmc3Reg8000 & 0x40) {
				std::swap(banks[0], banks[2]);
			}
			for(int i = 0; i < 4; i++) {
				SelectPrgPage(i, (banks[i] & prgAnd) | prgOr);
			}
		} else {
			SelectPrgPage4x(0, (prgOr | ((_outerRegs[3] << 1) & 0x0F)) & ~0x03);
		}

		uint8_t chr[8] = {
			(uint8_t)(_mmc3Regs[0] & 0xFE), (uint8_t)(_mmc3Regs[0] | 0x01),
			(uint8_t)(_mmc3Regs[1] & 0xFE), (uint8_t)(_mmc3Regs[1] | 0x01),
			_mmc3Regs[2], _mmc3Regs[3], _mmc3Regs[4], _mmc3Regs[5]
		};
		int chrSwap = (_mmc3Reg8000 & 0x80) ? 4 : 0;
		for(int i = 0; i < 8; i++) {
			SelectChrPage(i ^ chrSwap, (chr[i] & chrAnd) | chrOr);
		}

		if(_workRamSize > 0 || _saveRamSize > 0) {
			SetCpuMemoryMapping(0x6000, 0x7FFF, 0, HasBattery() ? PrgMemoryType::SaveRam : PrgMemoryType::WorkRam);
		} else {
			RemoveCpuMemoryMapping(0x6000, 0x7FFF);
		}

		if(GetMirroringType() != MirroringType::FourScreens) {
			SetMirroringType((_mmc3RegA000 & 0x01) ? MirroringType::Horizontal : MirroringType::Vertical);
		}
	}

	void WriteMmc3(uint16_t addr, uint8_t value)
	{
		switch(addr & 0xE001) {
			case 0x8000: _mmc3Reg8000 = value; _mmc3Index = value & 0x07; break;
			case 0x8001: _mmc3Regs[_mmc3Index] = value; break;
			case 0xA000: _mmc3RegA000 = value; break;
			case 0xA001: _mmc3RegA001 = value; break;
			case 0xC000: _mmc3IrqReloadValue = value; break;
			case 0xC001: _mmc3IrqCounter = 0; _mmc3IrqReload = true; break;
			case 0xE000:
				_mmc3IrqEnabled = false;
				_console->GetCpu()->ClearIrqSource(IRQSource::External);
				break;
			case 0xE001: _mmc3IrqEnabled = true; break;
		}
		UpdateState();
	}

	void ClockMmc3Irq(uint16_t addr)
	{
		if(addr & 0x1000) {
			bool risingEdge = _a12LowClock > 0 && (_console->GetMasterClock() - _a12LowClock) >= 3;
			_a12LowClock = 0;
			if(risingEdge) {
				if(_mmc3IrqCounter == 0 || _mmc3IrqReload) {
					_mmc3IrqCounter = _mmc3IrqReloadValue;
				} else {
					_mmc3IrqCounter--;
				}
				if(_mmc3IrqCounter == 0 && _mmc3IrqEnabled) {
					_console->GetCpu()->SetIrqSource(IRQSource::External);
				}
				_mmc3IrqReload = false;
			}
		} else if(_a12LowClock == 0) {
			_a12LowClock = _console->GetMasterClock();
		}
	}

protected:
	uint16_t GetOuterPrgPage(uint16_t page) override { return (page & 0x1F) | GetPrgOr(); }
	uint16_t GetOuterChrPage(uint16_t page) override { return (page & 0xFF) | GetChrOr(); }

	void InitMapper() override
	{
		ResetOuterBank();
		ResetMmc3();
		JyCompany::InitMapper();
	}

	void Reset(bool softReset) override
	{
		JyCompany::Reset(softReset);
		if(softReset) {
			_console->GetCpu()->ClearIrqSource(IRQSource::External);
			InitMapper();
		}
	}

	void UpdateState() override
	{
		if(IsJyMode()) {
			JyCompany::UpdateState();
		} else {
			UpdateMmc3State();
		}
	}

	void Serialize(Serializer& s) override
	{
		JyCompany::Serialize(s);
		SVArray(_outerRegs, 4);
		SV(_mmc3Index);
		SVArray(_mmc3Regs, 8);
		SV(_mmc3Reg8000);
		SV(_mmc3RegA000);
		SV(_mmc3RegA001);
		SV(_mmc3IrqReloadValue);
		SV(_mmc3IrqCounter);
		SV(_mmc3IrqReload);
		SV(_mmc3IrqEnabled);
		SV(_a12LowClock);
		if(!s.IsSaving()) {
			UpdateState();
		}
	}

	void WriteRegister(uint16_t addr, uint8_t value) override
	{
		if(addr < 0x8000) {
			if((addr & 0xF008) == 0x5008) {
				_outerRegs[addr & 0x03] = value;
				UpdateState();
			} else {
				JyCompany::WriteRegister(addr, value);
			}
		} else if(IsJyMode()) {
			JyCompany::WriteRegister(addr, value);
		} else {
			WriteMmc3(addr, value);
		}
	}

	void ProcessCpuClock() override
	{
		if(IsJyMode()) {
			JyCompany::ProcessCpuClock();
		} else {
			BaseProcessCpuClock();
		}
	}

	uint8_t MapperReadVram(uint16_t addr, MemoryOperationType type) override
	{
		if(IsJyMode()) {
			return JyCompany::MapperReadVram(addr, type);
		}
		return InternalReadVram(addr);
	}

public:
	void NotifyVramAddressChange(uint16_t addr) override
	{
		if(IsJyMode()) {
			JyCompany::NotifyVramAddressChange(addr);
		} else {
			ClockMmc3Irq(addr);
		}
	}
};
