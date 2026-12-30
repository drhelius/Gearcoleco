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

#ifndef MEGACARTMAPPER_H
#define MEGACARTMAPPER_H

#include "Mapper.h"
#include "Cartridge.h"

class MegaCartMapper : public Mapper
{
public:
    MegaCartMapper(Cartridge* pCartridge);
    virtual ~MegaCartMapper();

    virtual void Reset();
    virtual u8 Read(u16 address);
    virtual u8 Peek(u16 address);
    virtual void Write(u16 address, u8 value);
    virtual void SaveState(std::ostream& stream);
    virtual void LoadState(std::istream& stream);
    virtual u8 GetRomBank() { return m_RomBank; }
    virtual u32 GetRomBankAddress() { return m_RomBankAddress; }

private:
    u8 m_RomBank;
    u32 m_RomBankAddress;
    u16 m_Hotspot;
};

inline MegaCartMapper::MegaCartMapper(Cartridge* pCartridge) : Mapper(pCartridge)
{
    Reset();
}

inline MegaCartMapper::~MegaCartMapper()
{
}

inline void MegaCartMapper::Reset()
{
    m_RomBank = 0;
    m_RomBankAddress = 0;
    m_Hotspot = m_pCartridge->GetMegaCartHotspot();
}

inline u8 MegaCartMapper::Read(u16 address)
{
    u8* pRom = m_pCartridge->GetROM();
    int romSize = m_pCartridge->GetROMSize();

    if (address < 0xC000)
    {
        return pRom[(address & 0x3FFF) + (romSize - 0x4000)];
    }
    else
    {
        if (address >= m_Hotspot)
        {
            u8 old_bank = m_RomBank;
            m_RomBank = address & (m_pCartridge->GetROMBankCount() - 1);
            m_RomBankAddress = m_RomBank << 14;

            if (old_bank != m_RomBank)
                TraceMapperEvent(TRACE_MAPPER_BANK, address, (u8)address, 0, old_bank);
        }
        return pRom[(address & 0x3FFF) + m_RomBankAddress];
    }
}

inline u8 MegaCartMapper::Peek(u16 address)
{
    u8* pRom = m_pCartridge->GetROM();
    int romSize = m_pCartridge->GetROMSize();

    if (address < 0xC000)
    {
        return pRom[(address & 0x3FFF) + (romSize - 0x4000)];
    }
    else
    {
        u32 romBankAddress = m_RomBankAddress;
        if (address >= m_Hotspot)
        {
            u8 romBank = address & (m_pCartridge->GetROMBankCount() - 1);
            romBankAddress = romBank << 14;
        }
        return pRom[(address & 0x3FFF) + romBankAddress];
    }
}

inline void MegaCartMapper::Write(u16 address, u8 value)
{
    UNUSED(value);
    if (address >= m_Hotspot)
    {
        u8 old_bank = m_RomBank;
        m_RomBank = address & (m_pCartridge->GetROMBankCount() - 1);
        m_RomBankAddress = m_RomBank << 14;

        if (old_bank != m_RomBank)
            TraceMapperEvent(TRACE_MAPPER_BANK, address, value, 0, old_bank);
    }
    else
    {
        Debug("--> ** Attempting to write on ROM: %X %X", address, value);
    }
}

inline void MegaCartMapper::SaveState(std::ostream& stream)
{
    stream.write(reinterpret_cast<const char*> (&m_RomBank), sizeof(m_RomBank));
    stream.write(reinterpret_cast<const char*> (&m_RomBankAddress), sizeof(m_RomBankAddress));
}

inline void MegaCartMapper::LoadState(std::istream& stream)
{
    u8 bank = 0;
    u32 bank_address = 0;
    stream.read(reinterpret_cast<char*> (&bank), sizeof(bank));
    stream.read(reinterpret_cast<char*> (&bank_address), sizeof(bank_address));
    if (!stream.good() || (bank >= m_pCartridge->GetROMBankCount()) || (bank_address != ((u32)bank << 14)))
    {
        stream.setstate(std::ios::failbit);
        return;
    }
    m_RomBank = bank;
    m_RomBankAddress = bank_address;
}

#endif /* MEGACARTMAPPER_H */
