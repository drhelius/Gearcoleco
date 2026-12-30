/*
 * Gearcoleco - ColecoVision Emulator
 * Copyright (C) 2021  Ignacio Sanchez

 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * any later version.

 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.

 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see http://www.gnu.org/licenses/
 *
 */

#ifndef PHOENIXSGMMAPPER_H
#define PHOENIXSGMMAPPER_H

#include "Mapper.h"
#include "Cartridge.h"

#define PHOENIX_SGM_STATE_MAGIC 0x4D475350
#define PHOENIX_SGM_MAX_BANKS 0x100

class PhoenixSGMMapper : public Mapper
{
public:
    PhoenixSGMMapper(Cartridge* pCartridge);
    virtual ~PhoenixSGMMapper();

    virtual void Reset();
    virtual u8 Read(u16 address);
    virtual void Write(u16 address, u8 value);
    virtual void SaveState(std::ostream& stream);
    virtual void LoadState(std::istream& stream);
    virtual u8 GetBankReg(int index) { return (index >= 0 && index < 3) ? m_BankReg[index] : 0; }

private:
    inline u8 NormalizeBank(u8 value) const
    {
        return (u8)(value % m_BankCount);
    }

    inline u8 ReadROM(u32 offset) const
    {
        if (IsValidPointer(m_pROM) && offset < m_ROMSize)
            return m_pROM[offset];
        return 0xFF;
    }

private:
    u8* m_pROM;
    u32 m_ROMSize;
    u32 m_BankCount;
    u8 m_BankReg[3];
};

inline PhoenixSGMMapper::PhoenixSGMMapper(Cartridge* pCartridge) : Mapper(pCartridge)
{
    Reset();
}

inline PhoenixSGMMapper::~PhoenixSGMMapper()
{
}

inline void PhoenixSGMMapper::Reset()
{
    m_pROM = m_pCartridge->GetROM();
    m_ROMSize = (u32)MAX(m_pCartridge->GetROMSize(), 0);
    m_BankCount = CLAMP((m_ROMSize + 0x1FFF) / 0x2000, 1, PHOENIX_SGM_MAX_BANKS);
    m_BankReg[0] = NormalizeBank(1);
    m_BankReg[1] = NormalizeBank(2);
    m_BankReg[2] = NormalizeBank(3);
}

inline u8 PhoenixSGMMapper::Read(u16 address)
{
    // 8000-9FFF is fixed to bank 0
    if (address < 0xA000)
        return ReadROM(address & 0x1FFF);

    return ReadROM((u32)(address & 0x1FFF) + ((u32)m_BankReg[(address - 0xA000) >> 13] * 0x2000));
}

inline void PhoenixSGMMapper::Write(u16 address, u8 value)
{
    // FFFC -> A000-BFFF, FFFD -> C000-DFFF, FFFE -> E000-FFFF
    if ((address >= 0xFFFC) && (address <= 0xFFFE))
    {
        int bank_index = address & 0x0003;
        u8 old_bank = m_BankReg[bank_index];
        m_BankReg[bank_index] = NormalizeBank(value);

        if (old_bank != m_BankReg[bank_index])
            TraceMapperEvent(TRACE_MAPPER_BANK, address, value, (u8)bank_index, old_bank);
    }
    else
    {
        Debug("--> ** Attempting to write on ROM: %X %X", address, value);
    }
}

inline void PhoenixSGMMapper::SaveState(std::ostream& stream)
{
    u32 magic = PHOENIX_SGM_STATE_MAGIC;
    stream.write(reinterpret_cast<const char*>(&magic), sizeof(magic));
    stream.write(reinterpret_cast<const char*>(m_BankReg), sizeof(m_BankReg));
}

inline void PhoenixSGMMapper::LoadState(std::istream& stream)
{
    u32 magic = 0;
    u8 banks[3] = {};
    stream.read(reinterpret_cast<char*>(&magic), sizeof(magic));
    stream.read(reinterpret_cast<char*>(banks), sizeof(banks));
    if (!stream.good() || (magic != PHOENIX_SGM_STATE_MAGIC) || (banks[0] >= m_BankCount) ||
        (banks[1] >= m_BankCount) || (banks[2] >= m_BankCount))
    {
        stream.setstate(std::ios::failbit);
        return;
    }
    for (int i = 0; i < 3; i++)
        m_BankReg[i] = banks[i];
}

#endif /* PHOENIXSGMMAPPER_H */
