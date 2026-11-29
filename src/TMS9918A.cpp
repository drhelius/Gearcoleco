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

#include "TMS9918A.h"
#include "Processor.h"
#include "TraceLogger.h"

TMS9918A::TMS9918A(Processor* pProcessor)
{
    m_pProcessor = pProcessor;
    InitPointer(m_pTraceLogger);
    InitPointer(m_pInfoBuffer);
    InitPointer(m_pFrameBuffer);
    InitPointer(m_pVdpVRAM);
    m_bFirstByteInSequence = true;
    for (int i = 0; i < 8; i++)
        m_VdpRegister[i] = 0;
    m_VdpBuffer = 0;
    m_VdpAddress = 0;
    m_iCycleCounter = 0;
    m_VdpStatus = 0;
    m_iLinesPerFrame = 0;
    m_bPAL = false;
    m_LineEvents.vint = false;
    m_LineEvents.render = false;
    m_LineEvents.display = false;
    m_iRenderLine = 0;
    m_iMode = 0;
    m_bDisplayEnabled = false;
    m_bSpriteOvrRequest = false;
    m_bNoSpriteLimit = false;
    m_Overscan = OverscanDisabled;

    for (int i = 0; i < 48; i++)
        m_CustomPalette[i] = 0;

    m_pCurrentPalette = const_cast<u8*>(kPalette_888_coleco);
}

TMS9918A::~TMS9918A()
{
    SafeDeleteArray(m_pInfoBuffer);
    SafeDeleteArray(m_pFrameBuffer);
    SafeDeleteArray(m_pVdpVRAM);
}

void TMS9918A::Init()
{
    m_pFrameBuffer = new u16[GC_RESOLUTION_WIDTH_WITH_OVERSCAN * GC_RESOLUTION_HEIGHT_WITH_OVERSCAN];
    m_pInfoBuffer = new u8[GC_RESOLUTION_WIDTH * GC_LINES_PER_FRAME_PAL];
    m_pVdpVRAM = new u8[0x4000];
    InitPalettes();
    Reset(false);
}

void TMS9918A::SetTraceLogger(TraceLogger* pTraceLogger)
{
    m_pTraceLogger = pTraceLogger;
}

void TMS9918A::LogVDPEvent(u8 event, u8 reg, u8 raw, int sprite, int auxiliary)
{
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    GC_Trace_Entry e = {};
    e.type = TRACE_VDP;
    e.vdp.event = event;
    e.vdp.reg = reg;
    e.vdp.raw = raw;
    e.vdp.mode = (u8)m_iMode;
    e.vdp.sprite = (u8)sprite;
    e.vdp.line = (u16)m_iRenderLine;
    e.vdp.hpos = (u16)m_iCycleCounter;
    e.vdp.auxiliary = (u16)auxiliary;

    switch (event)
    {
        case TRACE_VDP_REG_WRITE:
            e.vdp.effective = m_VdpRegister[reg];
            break;
        case TRACE_VDP_NMI_REQUEST:
            e.vdp.raw = auxiliary ? raw : m_VdpRegister[reg];
            e.vdp.effective = m_VdpRegister[reg];
            e.vdp.status_before = m_VdpStatus;
            e.vdp.status_after = m_VdpStatus;
            break;
        case TRACE_VDP_VINT_FLAG:
        case TRACE_VDP_VBLANK:
            e.vdp.status_before = m_VdpStatus;
            e.vdp.status_after = SetBit(m_VdpStatus, 7);
            break;
        case TRACE_VDP_STATUS_READ:
            e.vdp.raw = m_VdpStatus;
            e.vdp.effective = m_VdpStatus;
            e.vdp.status_before = m_VdpStatus;
            e.vdp.status_after = m_VdpStatus & 0x1F;
            break;
        case TRACE_VDP_DISPLAY_CHANGE:
        {
            bool display = IsSetBit(m_VdpRegister[1], 6);
            if (display == m_bDisplayEnabled)
                return;
            e.vdp.reg = 1;
            e.vdp.raw = m_VdpRegister[1];
            e.vdp.effective = m_VdpRegister[1];
            e.vdp.auxiliary = display ? 1 : 0;
            break;
        }
        case TRACE_VDP_DATA_READ:
            e.vdp.raw = m_VdpBuffer;
            e.vdp.effective = m_pVdpVRAM[m_VdpAddress];
            e.vdp.address = (m_VdpAddress - 1) & 0x3FFF;
            e.vdp.auxiliary = (m_VdpAddress + 1) & 0x3FFF;
            break;
        case TRACE_VDP_DATA_WRITE:
            e.vdp.effective = raw;
            e.vdp.address = m_VdpAddress;
            e.vdp.auxiliary = (m_VdpAddress + 1) & 0x3FFF;
            break;
        case TRACE_VDP_SPRITE_OVERFLOW:
            e.vdp.status_before = m_VdpStatus;
            e.vdp.status_after = SetBit(m_VdpStatus, 6);
            e.vdp.status_after = (e.vdp.status_after & 0xE0) | (u8)sprite;
            break;
        case TRACE_VDP_SPRITE_COLLISION:
            e.vdp.status_before = m_VdpStatus;
            e.vdp.status_after = SetBit(m_VdpStatus, 5);
            break;
        default:
            break;
    }

    m_pTraceLogger->TraceLog(e);
#else
    UNUSED(event);
    UNUSED(reg);
    UNUSED(raw);
    UNUSED(sprite);
    UNUSED(auxiliary);
#endif
}

void TMS9918A::LogSpriteBudget(int line)
{
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    bool trace_budget = m_pTraceLogger->IsEventEnabled(TRACE_VDP, TRACE_VDP_SPRITE_BUDGET);
    bool trace_limit = m_pTraceLogger->IsEventEnabled(TRACE_VDP, TRACE_VDP_SPRITE_LIMIT);

    if (!trace_budget && !trace_limit)
        return;

    int requested = 0;
    int sprite_size = IsSetBit(m_VdpRegister[1], 1) ? 16 : 8;

    if (IsSetBit(m_VdpRegister[1], 0))
        sprite_size *= 2;

    for (int sprite = 0; sprite < GC_MAX_SPRITES; sprite++)
    {
        int sprite_y = m_SpriteAttribLatch[sprite << 2];

        if (sprite_y == 0xD0)
            break;

        if (sprite_y > 0xE0)
            sprite_y -= 0x100;

        sprite_y++;

        if ((sprite_y <= line) && ((sprite_y + sprite_size) > line))
            requested++;
    }

    bool limit = requested > 4;

    if (!trace_budget && !limit)
        return;

    GC_Trace_Entry e = {};
    e.type = TRACE_VDP;
    e.vdp.raw = 4;
    e.vdp.effective = (u8)(m_bNoSpriteLimit ? requested : MIN(requested, 4));
    e.vdp.mode = (u8)m_iMode;
    e.vdp.line = (u16)line;
    e.vdp.hpos = (u16)m_iCycleCounter;
    e.vdp.auxiliary = (u16)requested;

    if (trace_budget)
    {
        e.vdp.event = TRACE_VDP_SPRITE_BUDGET;
        m_pTraceLogger->TraceLog(e);
    }

    if (trace_limit && limit)
    {
        e.vdp.event = TRACE_VDP_SPRITE_LIMIT;
        m_pTraceLogger->TraceLog(e);
    }
#else
    UNUSED(line);
#endif
}

void TMS9918A::LogMissedVBlank()
{
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    u32 misses = m_pProcessor->UpdateVBlankWatch();

    if (misses == 0)
        return;

    GC_Trace_Entry e = {};
    e.type = TRACE_VDP;
    e.vdp.event = TRACE_VDP_MISSED_VBLANK;
    e.vdp.address = m_pProcessor->GetVBlankWatchAddress();
    e.vdp.raw = (m_pProcessor->GetVBlankWatchAccess(true) ? 0x01 : 0x00) |
        (m_pProcessor->GetVBlankWatchAccess(false) ? 0x02 : 0x00);
    e.vdp.auxiliary = (u16)MIN(misses, 0xFFFFU);
    e.vdp.mode = (u8)m_iMode;
    e.vdp.line = (u16)m_iRenderLine;
    e.vdp.hpos = (u16)m_iCycleCounter;
    m_pTraceLogger->TraceLog(e);
#endif
}

void TMS9918A::Reset(bool bPAL)
{
    m_bPAL = bPAL;
    m_iLinesPerFrame = bPAL ? GC_LINES_PER_FRAME_PAL : GC_LINES_PER_FRAME_NTSC;
    m_bFirstByteInSequence = true;
    m_VdpBuffer = 0;
    m_VdpAddress = 0;
    m_VdpStatus = 0;

    for (int i = 0; i < (GC_RESOLUTION_WIDTH_WITH_OVERSCAN * GC_RESOLUTION_HEIGHT_WITH_OVERSCAN); i++)
        m_pFrameBuffer[i] = 1;
    for (int i = 0; i < (GC_RESOLUTION_WIDTH * GC_LINES_PER_FRAME_PAL); i++)
        m_pInfoBuffer[i] = 0;
    for (int i = 0; i < 0x4000; i++)
        m_pVdpVRAM[i] = 0;
    for (int i = 0; i < 8; i++)
        m_VdpRegister[i] = 0;

    m_bDisplayEnabled = false;
    m_bSpriteOvrRequest = false;
    m_iMode = 0;

    m_LineEvents.vint = false;
    m_LineEvents.display = false;
    m_LineEvents.render = false;

    m_iCycleCounter = 0;
    m_iRenderLine = 0;

    for (int i = 0; i < (GC_MAX_SPRITES * 4); i++)
        m_SpriteAttribLatch[i] = 0;

    m_Timing[TIMING_VINT] = 220;
    m_Timing[TIMING_RENDER] = 195;
    m_Timing[TIMING_DISPLAY] = 37;
}

void TMS9918A::SetNoSpriteLimit(bool noSpriteLimit)
{
    m_bNoSpriteLimit = noSpriteLimit;
}

bool TMS9918A::Tick(unsigned int clockCycles)
{
    bool return_vblank = false;

    m_iCycleCounter += clockCycles;

    ///// VINT /////
    if (m_iRenderLine == GC_RESOLUTION_HEIGHT)
    {
        if (!m_LineEvents.vint && (m_iCycleCounter >= m_Timing[TIMING_VINT]))
        {
            m_LineEvents.vint = true;

            TraceMissedVBlank();

            if (IsSetBit(m_VdpRegister[1], 5) && !IsSetBit(m_VdpStatus, 7))
            {
                m_pProcessor->RequestNMI();
                TraceVDPEvent(TRACE_VDP_NMI_REQUEST, 1);
            }

            TraceVDPEvent(TRACE_VDP_VINT_FLAG);
            TraceVDPEvent(TRACE_VDP_VBLANK);
            m_VdpStatus = SetBit(m_VdpStatus, 7);
        }
    }

    ///// DISPLAY ON/OFF /////
    if (!m_LineEvents.display && (m_iCycleCounter >= m_Timing[TIMING_DISPLAY]))
    {
        m_LineEvents.display = true;
        TraceVDPEvent(TRACE_VDP_DISPLAY_CHANGE);
        m_bDisplayEnabled = IsSetBit(m_VdpRegister[1], 6);
    }

    ///// RENDER /////
    if (!m_LineEvents.render && (m_iCycleCounter >= m_Timing[TIMING_RENDER]))
    {
        m_LineEvents.render = true;
        ScanLine(m_iRenderLine);
    }

    ///// END OF LINE /////
    if (m_iCycleCounter >= GC_CYCLES_PER_LINE)
    {
        LatchSpriteAttributes();
        if (m_iRenderLine == GC_RESOLUTION_HEIGHT)
            return_vblank = true;
        m_iRenderLine++;
        m_iRenderLine %= m_iLinesPerFrame;
        if (m_iRenderLine == 0)
            TraceVDPEvent(TRACE_VDP_FRAME);
        m_iCycleCounter -= GC_CYCLES_PER_LINE;
        m_LineEvents.vint = false;
        m_LineEvents.render = false;
        m_LineEvents.display = false;
    }

    return return_vblank;
}

u8 TMS9918A::GetDataPort()
{
    m_bFirstByteInSequence = true;
    u8 ret = m_VdpBuffer;
    TraceVDPEvent(TRACE_VDP_DATA_READ);
    m_VdpBuffer = m_pVdpVRAM[m_VdpAddress];
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    m_pProcessor->CheckMemoryBreakpoints(Processor::GC_BREAKPOINT_TYPE_VRAM, m_VdpAddress, true);
#endif
    m_VdpAddress = (m_VdpAddress + 1) & 0x3FFF;
    return ret;
}

u8 TMS9918A::GetStatusFlags()
{
    m_bFirstByteInSequence = true;
    u8 ret = m_VdpStatus;
    TraceVDPEvent(TRACE_VDP_STATUS_READ);
    m_VdpStatus &= 0x1F;
    return ret;
}

void TMS9918A::WriteData(u8 data)
{
    m_bFirstByteInSequence = true;
    TraceVDPEvent(TRACE_VDP_DATA_WRITE, 0xFF, data);
    m_VdpBuffer = data;
    m_pVdpVRAM[m_VdpAddress] = data;
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    m_pProcessor->CheckMemoryBreakpoints(Processor::GC_BREAKPOINT_TYPE_VRAM, m_VdpAddress, false);
#endif
    m_VdpAddress = (m_VdpAddress + 1) & 0x3FFF;
}

void TMS9918A::RemapVRAM(bool memory16K)
{
    u8* remapped_vram = new u8[0x4000];

    if (memory16K)
    {
        for (int address = 0; address < 0x4000; address += 0x40)
        {
            int mapped_address = (address & 0x203F) | ((address & 0x1000) >> 6) |
                ((address & 0x0FC0) << 1);

            for (int i = 0; i < 0x40; i++)
                remapped_vram[mapped_address + i] = m_pVdpVRAM[address + i];
        }
    }
    else
    {
        for (int address = 0; address < 0x4000; address += 0x40)
        {
            int mapped_address = (address & 0x203F) | ((address & 0x1000) >> 6) |
                ((address & 0x0FC0) << 1);

            for (int i = 0; i < 0x40; i++)
                remapped_vram[address + i] = m_pVdpVRAM[mapped_address + i];
        }
    }

    for (int i = 0; i < 0x4000; i++)
        m_pVdpVRAM[i] = remapped_vram[i];

    SafeDeleteArray(remapped_vram);
}

void TMS9918A::WriteControl(u8 control)
{
    if (m_bFirstByteInSequence)
    {
        m_bFirstByteInSequence = false;
        m_VdpAddress = (m_VdpAddress & 0x3F00) | control;
    }
    else
    {
        m_bFirstByteInSequence = true;
        u8 data = (u8)m_VdpAddress;
        m_VdpAddress = ((control & 0x3F) << 8) | data;

        switch (control & 0xC0)
        {
            case 0x00:
            {
                m_VdpBuffer = m_pVdpVRAM[m_VdpAddress];
                m_VdpAddress = (m_VdpAddress + 1) & 0x3FFF;
                break;
            }
            case 0x80:
            case 0xC0:
            {
                bool old_nmi = IsSetBit(m_VdpRegister[1], 5);
                bool old_memory_16k = IsSetBit(m_VdpRegister[1], 7);
                u8 masks[8] = { 0x03, 0xFB, 0x0F, 0xFF, 0x07, 0x7F, 0x07, 0xFF };
                u8 reg = control & 0x07;
                m_VdpRegister[reg] = data & masks[reg];

                if ((reg == 1) && (old_memory_16k != IsSetBit(m_VdpRegister[1], 7)))
                    RemapVRAM(IsSetBit(m_VdpRegister[1], 7));

                if (reg < 2)
                {
                    m_iMode = ((m_VdpRegister[1] & 0x08) >> 1) | (m_VdpRegister[0] & 0x02) |
                        ((m_VdpRegister[1] & 0x10) >> 4);
                }
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
                m_pProcessor->CheckMemoryBreakpoints(Processor::GC_BREAKPOINT_TYPE_VDP_REGISTER, reg, false);
#endif
                TraceVDPEvent(TRACE_VDP_REG_WRITE, reg, data);

                if ((reg == 1) && IsSetBit(m_VdpRegister[1], 5) && (!old_nmi) && IsSetBit(m_VdpStatus, 7))
                {
                    m_pProcessor->RequestNMI();
                    TraceVDPEvent(TRACE_VDP_NMI_REQUEST, reg, data, 0xFF, 1);
                }

                break;
            }
        }
    }
}

bool TMS9918A::IsPAL()
{
    return m_bPAL;
}

u8 TMS9918A::GetBufferReg()
{
    return m_VdpBuffer;
}

u16 TMS9918A::GetAddressReg()
{
    return m_VdpAddress;
}

u8 TMS9918A::GetStatusReg()
{
    return m_VdpStatus;
}

int TMS9918A::GetRenderLine()
{
    return m_iRenderLine;
}

int TMS9918A::GetCycleCounter()
{
    return m_iCycleCounter;
}

bool TMS9918A::GetLatch()
{
    return m_bFirstByteInSequence;
}

void TMS9918A::ScanLine(int line)
{
    if (m_bDisplayEnabled)
    {
        if (line < GC_RESOLUTION_HEIGHT)
        {
            RenderBackground(line);

            if ((m_iMode & 0x01) == 0)
            {
                RenderSprites(line);
                TraceSpriteBudget(line);
            }
        }
    }
    else
    {
        if (line < GC_RESOLUTION_HEIGHT)
        {
            u16 color = ResolveBackdropColor();
            int line_width = line * GC_RESOLUTION_WIDTH;

            for (int scx = 0; scx < GC_RESOLUTION_WIDTH; scx++)
            {
                int pixel = line_width + scx;
                m_pFrameBuffer[pixel] = color;
                m_pInfoBuffer[pixel] = 0;
            }
        }
    }
}

void TMS9918A::LatchSpriteAttributes()
{
    u16 sprite_attribute_addr = (m_VdpRegister[5] & 0x7F) << 7;

    for (int i = 0; i < (GC_MAX_SPRITES * 4); i++)
        m_SpriteAttribLatch[i] = m_pVdpVRAM[sprite_attribute_addr + i];
}

void TMS9918A::RenderBackground(int line)
{
    int line_offset = line * GC_RESOLUTION_WIDTH;

    int name_table_addr = m_VdpRegister[2] << 10;
    int color_table_addr = m_VdpRegister[3] << 6;
    int pattern_table_addr = m_VdpRegister[4] << 11;
    int region_mask = ((m_VdpRegister[4] & 0x03) << 8) | 0xFF;
    int color_mask = ((m_VdpRegister[3] & 0x7F) << 3) | 0x07;
    int backdrop_color = ResolveBackdropColor();

    int tile_y = line >> 3;
    int tile_y_offset = line & 7;
    int region = 0;

    switch (m_iMode)
    {
        case 1:
        case 3:
        {
            if (m_iMode == 3)
            {
                pattern_table_addr &= 0x2000;
                region = (tile_y & 0x18) << 5;
            }

            int fg_color = (m_VdpRegister[7] >> 4) & 0x0F;
            int bg_color = backdrop_color;
            fg_color = (fg_color > 0) ? fg_color : backdrop_color;

            for (int i = 0; i < 6; i++)
            {
                int pixel = line_offset + i;
                m_pFrameBuffer[pixel] = bg_color;
                m_pInfoBuffer[pixel] = 0x00;
            }

            for (int i = 0; i < 10; i++)
            {
                int pixel = line_offset + 246 + i;
                m_pFrameBuffer[pixel] = bg_color;
                m_pInfoBuffer[pixel] = 0x00;
            }

            for (int tile_x = 0; tile_x < 40; tile_x++)
            {
                int tile_number = (tile_y * 40) + tile_x;
                int name_tile_addr = name_table_addr + tile_number;
                int name_tile = m_pVdpVRAM[name_tile_addr];

                if (m_iMode == 3)
                    name_tile = (name_tile + region) & region_mask;

                u8 pattern_line = m_pVdpVRAM[pattern_table_addr + (name_tile << 3) + tile_y_offset];

                int screen_offset = line_offset + (tile_x * 6) + 6;

                for (int tile_pixel = 0; tile_pixel < 6; tile_pixel++)
                {
                    int pixel = screen_offset + tile_pixel;
                    m_pFrameBuffer[pixel] = IsSetBit(pattern_line, 7 - tile_pixel) ? fg_color : bg_color;
                    m_pInfoBuffer[pixel] = 0x00;
                }
            }
            return;
        }
        case 2:
        {
            pattern_table_addr &= 0x2000;
            color_table_addr &= 0x2000;
            region = (tile_y & 0x18) << 5;
            break;
        }
        case 4:
        {
            break;
        }
        case 5:
        case 7:
        {
            int fg_color = (m_VdpRegister[7] >> 4) & 0x0F;
            int bg_color = backdrop_color;
            fg_color = (fg_color > 0) ? fg_color : backdrop_color;

            for (int i = 0; i < GC_RESOLUTION_WIDTH; i++)
            {
                int pixel = line_offset + i;
                m_pFrameBuffer[pixel] = bg_color;
                m_pInfoBuffer[pixel] = 0x00;
            }

            for (int tile_x = 0; tile_x < 40; tile_x++)
            {
                int screen_offset = line_offset + (tile_x * 6) + 8;

                for (int tile_pixel = 0; tile_pixel < 4; tile_pixel++)
                    m_pFrameBuffer[screen_offset + tile_pixel] = fg_color;
            }
            return;
        }
        case 6:
        {
            pattern_table_addr &= 0x2000;
            region = (tile_y & 0x18) << 5;
            break;
        }
    }

    for (int tile_x = 0; tile_x < 32; tile_x++)
    {
        int tile_number = (tile_y << 5) + tile_x;
        int name_tile_addr = name_table_addr + tile_number;
        int name_tile = m_pVdpVRAM[name_tile_addr];
        u8 pattern_line = 0;
        u8 color_line = 0;

        if ((m_iMode == 4) || (m_iMode == 6))
        {
            if (m_iMode == 6)
                name_tile = (name_tile + region) & region_mask;

            int offset_color = pattern_table_addr + (name_tile << 3) + ((line >> 2) & 0x07);
            color_line = m_pVdpVRAM[offset_color];

            int left_color = color_line >> 4;
            int right_color = color_line & 0x0F;
            left_color = (left_color > 0) ? left_color : backdrop_color;
            right_color = (right_color > 0) ? right_color : backdrop_color;

            int screen_offset = line_offset + (tile_x << 3);

            for (int tile_pixel = 0; tile_pixel < 4; tile_pixel++)
            {
                int pixel = screen_offset + tile_pixel;
                m_pFrameBuffer[pixel] = left_color;
                m_pInfoBuffer[pixel] = 0x00;
            }

            for (int tile_pixel = 4; tile_pixel < 8; tile_pixel++)
            {
                int pixel = screen_offset + tile_pixel;
                m_pFrameBuffer[pixel] = right_color;
                m_pInfoBuffer[pixel] = 0x00;
            }

            continue;
        }
        else if (m_iMode == 0)
        {
            pattern_line = m_pVdpVRAM[pattern_table_addr + (name_tile << 3) + tile_y_offset];
            color_line = m_pVdpVRAM[color_table_addr + (name_tile >> 3)];
        }
        else if (m_iMode == 2)
        {
            name_tile += region;
            pattern_line = m_pVdpVRAM[pattern_table_addr + ((name_tile & region_mask) << 3) + tile_y_offset];
            color_line = m_pVdpVRAM[color_table_addr + ((name_tile & color_mask) << 3) + tile_y_offset];
        }

        int fg_color = color_line >> 4;
        int bg_color = color_line & 0x0F;
        fg_color = (fg_color > 0) ? fg_color : backdrop_color;
        bg_color = (bg_color > 0) ? bg_color : backdrop_color;

        int screen_offset = line_offset + (tile_x << 3);

        for (int tile_pixel = 0; tile_pixel < 8; tile_pixel++)
        {
            int pixel = screen_offset + tile_pixel;
            m_pFrameBuffer[pixel] = IsSetBit(pattern_line, 7 - tile_pixel) ? fg_color : bg_color;
            m_pInfoBuffer[pixel] = 0x00;
        }
    }
}

void TMS9918A::RenderSprites(int line)
{
    int sprite_count = 0;
    int line_width = line * GC_RESOLUTION_WIDTH;
    int sprite_size = IsSetBit(m_VdpRegister[1], 1) ? 16 : 8;
    bool sprite_zoom = IsSetBit(m_VdpRegister[1], 0);

    if (sprite_zoom)
        sprite_size *= 2;

    u16 sprite_pattern_addr = (m_VdpRegister[6] & 0x07) << 11;

    int max_sprite = GC_MAX_SPRITES - 1;

    for (int sprite = 0; sprite <= max_sprite; sprite++)
    {
        int o = sprite << 2;

        if (m_SpriteAttribLatch[o] == 0xD0)
        {
            max_sprite = sprite - 1;
            break;
        }
    }

    for (int sprite = 0; sprite <= max_sprite; sprite++)
    {
        int attrib_i = sprite << 2;
        int sprite_y = m_SpriteAttribLatch[attrib_i];

        if (sprite_y > 0xE0)
            sprite_y -= 0x100;

        sprite_y++;

        if ((sprite_y > line) || ((sprite_y + sprite_size) <= line))
            continue;

        sprite_count++;

        if (!IsSetBit(m_VdpStatus, 7) && !IsSetBit(m_VdpStatus, 6) && (sprite_count > 4))
        {
            TraceVDPEvent(TRACE_VDP_SPRITE_OVERFLOW, 0xFF, 0, sprite);
            m_VdpStatus = SetBit(m_VdpStatus, 6);
            m_VdpStatus = (m_VdpStatus & 0xE0) | sprite;
        }

        int sprite_color = m_SpriteAttribLatch[attrib_i + 3] & 0x0F;
        bool hardware_sprite = sprite_count < 5;

        int sprite_shift = (m_SpriteAttribLatch[attrib_i + 3] & 0x80) ? 32 : 0;
        int sprite_x = m_SpriteAttribLatch[attrib_i + 1] - sprite_shift;

        if (sprite_x >= GC_RESOLUTION_WIDTH)
            continue;

        int sprite_tile = m_SpriteAttribLatch[attrib_i + 2];
        sprite_tile &= IsSetBit(m_VdpRegister[1], 1) ? 0xFC : 0xFF;

        int sprite_line_addr = sprite_pattern_addr + (sprite_tile << 3) +
                               ((line - sprite_y) >> (sprite_zoom ? 1 : 0));

        for (int tile_x = 0; tile_x < sprite_size; tile_x++)
        {
            int sprite_pixel_x = sprite_x + tile_x;

            if (sprite_pixel_x >= GC_RESOLUTION_WIDTH)
                break;
            if (sprite_pixel_x < 0)
                continue;

            int pixel = line_width + sprite_pixel_x;

            bool sprite_pixel = false;

            int tile_x_adjusted = tile_x >> (sprite_zoom ? 1 : 0);

            if (tile_x_adjusted < 8)
                sprite_pixel = IsSetBit(m_pVdpVRAM[sprite_line_addr], 7 - tile_x_adjusted);
            else
                sprite_pixel = IsSetBit(m_pVdpVRAM[sprite_line_addr + 16], 15 - tile_x_adjusted);

            if (!sprite_pixel)
                continue;

            if ((hardware_sprite || m_bNoSpriteLimit) &&
                !IsSetBit(m_pInfoBuffer[pixel], 0) && (sprite_color > 0))
            {
                m_pFrameBuffer[pixel] = sprite_color;
                m_pInfoBuffer[pixel] = SetBit(m_pInfoBuffer[pixel], 0);
            }

            if (!hardware_sprite)
                continue;

            if (IsSetBit(m_pInfoBuffer[pixel], 1))
            {
                if (!IsSetBit(m_VdpStatus, 5))
                {
                    TraceVDPEvent(TRACE_VDP_SPRITE_COLLISION, 0xFF, 0,
                        sprite, sprite_pixel_x);
                    m_VdpStatus = SetBit(m_VdpStatus, 5);
                }
            }
            else
            {
                m_pInfoBuffer[pixel] = SetBit(m_pInfoBuffer[pixel], 1);
            }
        }
    }
}


void TMS9918A::Render32bit(u16* srcFrameBuffer, u8* dstFrameBuffer, GC_Color_Format pixelFormat, int size, bool overscan)
{
    int x = 0;
    int y = 0;
    int overscan_h_l = 0;
    int overscan_v = 0;
    int overscan_content_v = 0;
    int overscan_content_h = 0;
    int overscan_total_width = GC_RESOLUTION_WIDTH;
    int overscan_total_height = 0;
    bool overscan_enabled = false;
    int overscan_color = ResolveBackdropColor() * 3;
    int buffer_size = size * 4;
    bool bgr = (pixelFormat == GC_PIXEL_BGRA8888);

    if (overscan && (m_Overscan != OverscanDisabled))
    {
        overscan_enabled = true;
        overscan_content_v = GC_RESOLUTION_HEIGHT;
        overscan_v = m_bPAL ? GC_RESOLUTION_OVERSCAN_V_PAL : GC_RESOLUTION_OVERSCAN_V;
        overscan_total_height = overscan_content_v + (overscan_v * 2);
    }

    if (overscan && (m_Overscan == OverscanFull320))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_320_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_320_R;
    }

    if (overscan && (m_Overscan == OverscanFull284))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_284_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_284_R;
    }

    for (int i = 0, j = 0; j < buffer_size; j += 4)
    {
        u16 src_color = 0;
        if (overscan_enabled)
        {
            bool is_h_overscan = (overscan_h_l > 0) && (x < overscan_h_l || x >= (overscan_h_l + overscan_content_h));
            bool is_v_overscan = (overscan_v > 0) && (y < overscan_v || y >= (overscan_v + overscan_content_v));

            if (is_h_overscan || is_v_overscan)
                src_color = overscan_color;
            else
                src_color = srcFrameBuffer[i++] * 3;

            if (++x == overscan_total_width)
            {
                x = 0;
                if (++y == overscan_total_height)
                {
                    y = 0;
                }
            }
        }
        else
            src_color = srcFrameBuffer[i++] * 3;

        dstFrameBuffer[j + 0] = bgr ? m_pCurrentPalette[src_color + 2] : m_pCurrentPalette[src_color];
        dstFrameBuffer[j + 1] = m_pCurrentPalette[src_color + 1];
        dstFrameBuffer[j + 2] = bgr ? m_pCurrentPalette[src_color] : m_pCurrentPalette[src_color + 2];
        dstFrameBuffer[j + 3] = 0xFF;
    }
}

void TMS9918A::Render16bit(u16* srcFrameBuffer, u8* dstFrameBuffer, GC_Color_Format pixelFormat, int size, bool overscan)
{
    int x = 0;
    int y = 0;
    int overscan_h_l = 0;
    int overscan_v = 0;
    int overscan_content_v = 0;
    int overscan_content_h = 0;
    int overscan_total_width = GC_RESOLUTION_WIDTH;
    int overscan_total_height = 0;
    bool overscan_enabled = false;
    int overscan_color = ResolveBackdropColor();
    int buffer_size = size * 2;
    bool bgr = ((pixelFormat == GC_PIXEL_BGR555) || (pixelFormat == GC_PIXEL_BGR565));
    bool green_6bit = (pixelFormat == GC_PIXEL_RGB565) || (pixelFormat == GC_PIXEL_BGR565);
    const u16* pal;

    if (bgr)
        pal = green_6bit ? m_palette_565_bgr : m_palette_555_bgr;
    else
        pal = green_6bit ? m_palette_565_rgb : m_palette_555_rgb;

    if (overscan && (m_Overscan != OverscanDisabled))
    {
        overscan_enabled = true;
        overscan_content_v = GC_RESOLUTION_HEIGHT;
        overscan_v = m_bPAL ? GC_RESOLUTION_OVERSCAN_V_PAL : GC_RESOLUTION_OVERSCAN_V;
        overscan_total_height = overscan_content_v + (overscan_v * 2);
    }

    if (overscan && (m_Overscan == OverscanFull320))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_320_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_320_R;
    }

    if (overscan && (m_Overscan == OverscanFull284))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_284_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_284_R;
    }

    for (int i = 0, j = 0; j < buffer_size; j += 2)
    {
        u16 src_color = 0;
        if (overscan_enabled)
        {
            bool is_h_overscan = (overscan_h_l > 0) && (x < overscan_h_l || x >= (overscan_h_l + overscan_content_h));
            bool is_v_overscan = (overscan_v > 0) && (y < overscan_v || y >= (overscan_v + overscan_content_v));

            if (is_h_overscan || is_v_overscan)
                src_color = overscan_color;
            else
                src_color = srcFrameBuffer[i++];

            if (++x == overscan_total_width)
            {
                x = 0;
                if (++y == overscan_total_height)
                {
                    y = 0;
                }
            }
        }
        else
            src_color = srcFrameBuffer[i++];

        *(u16*)(&dstFrameBuffer[j]) = pal[src_color];
    }
}

void TMS9918A::RenderIndices(u16* srcFrameBuffer, u8* dstIndexBuffer, int size, bool overscan)
{
    int x = 0;
    int y = 0;
    int overscan_h_l = 0;
    int overscan_v = 0;
    int overscan_content_v = 0;
    int overscan_content_h = 0;
    int overscan_total_width = GC_RESOLUTION_WIDTH;
    int overscan_total_height = 0;
    bool overscan_enabled = false;
    u8 overscan_color = (u8)ResolveBackdropColor();

    if (overscan && (m_Overscan != OverscanDisabled))
    {
        overscan_enabled = true;
        overscan_content_v = GC_RESOLUTION_HEIGHT;
        overscan_v = m_bPAL ? GC_RESOLUTION_OVERSCAN_V_PAL : GC_RESOLUTION_OVERSCAN_V;
        overscan_total_height = overscan_content_v + (overscan_v * 2);
    }

    if (overscan && (m_Overscan == OverscanFull320))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_320_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_320_R;
    }

    if (overscan && (m_Overscan == OverscanFull284))
    {
        overscan_content_h = GC_RESOLUTION_WIDTH;
        overscan_h_l = GC_RESOLUTION_SMS_OVERSCAN_H_284_L;
        overscan_total_width = overscan_content_h + overscan_h_l + GC_RESOLUTION_SMS_OVERSCAN_H_284_R;
    }

    for (int i = 0, j = 0; j < size; j++)
    {
        if (overscan_enabled)
        {
            bool is_h_overscan = (overscan_h_l > 0) && (x < overscan_h_l || x >= (overscan_h_l + overscan_content_h));
            bool is_v_overscan = (overscan_v > 0) && (y < overscan_v || y >= (overscan_v + overscan_content_v));

            if (is_h_overscan || is_v_overscan)
                dstIndexBuffer[j] = overscan_color;
            else
                dstIndexBuffer[j] = (u8)srcFrameBuffer[i++];

            if (++x == overscan_total_width)
            {
                x = 0;
                if (++y == overscan_total_height)
                {
                    y = 0;
                }
            }
        }
        else
            dstIndexBuffer[j] = (u8)srcFrameBuffer[i++];
    }
}

void TMS9918A::SetCustomPalette(GC_Color* palette)
{
    for (int i = 0; i < 16; i++)
    {
        int p = i * 3;
        m_CustomPalette[p] = palette[i].red;
        m_CustomPalette[p + 1] = palette[i].green;
        m_CustomPalette[p + 2] = palette[i].blue;
    }

    m_pCurrentPalette = m_CustomPalette;
    InitPalettes();
}

void TMS9918A::SetPredefinedPalette(int palette)
{
    const u8* predefined;

    switch (palette)
    {
        case 0:
            predefined = kPalette_888_coleco;
            break;
        case 1:
            predefined = kPalette_888_tms9918;
            break;
        default:
            predefined = NULL;
    }

    if (IsValidPointer(predefined))
    {
        m_pCurrentPalette = const_cast<u8*>(predefined);
        InitPalettes();
    }
}

void TMS9918A::InitPalettes()
{
    for (int i=0,j=0; i<16; i++,j+=3)
    {
        u8 red = m_pCurrentPalette[j];
        u8 green = m_pCurrentPalette[j+1];
        u8 blue = m_pCurrentPalette[j+2];

        u8 red_5 = red * 31 / 255;
        u8 green_5 = green * 31 / 255;
        u8 green_6 = green * 63 / 255;
        u8 blue_5 = blue * 31 / 255;

        m_palette_565_rgb[i] = red_5 << 11 | green_6 << 5 | blue_5;
        m_palette_555_rgb[i] = red_5 << 10 | green_5 << 5 | blue_5;
        m_palette_565_bgr[i] = blue_5 << 11 | green_6 << 5 | red_5;
        m_palette_555_bgr[i] = blue_5 << 10 | green_5 << 5 | red_5;
    }
}

void TMS9918A::SetOverscan(Overscan overscan)
{
    m_Overscan = overscan;
}

TMS9918A::Overscan TMS9918A::GetOverscan()
{
    return m_Overscan;
}

void TMS9918A::GetBackdropColor(u8* rgb)
{
    int color = ResolveBackdropColor() * 3;
    rgb[0] = m_pCurrentPalette[color];
    rgb[1] = m_pCurrentPalette[color + 1];
    rgb[2] = m_pCurrentPalette[color + 2];
}

void TMS9918A::SaveState(std::ostream& stream)
{
    stream.write(reinterpret_cast<const char*> (m_pInfoBuffer), GC_RESOLUTION_WIDTH * GC_LINES_PER_FRAME_PAL);
    stream.write(reinterpret_cast<const char*> (m_pVdpVRAM), 0x4000);
    stream.write(reinterpret_cast<const char*> (&m_bFirstByteInSequence), sizeof(m_bFirstByteInSequence));
    stream.write(reinterpret_cast<const char*> (m_VdpRegister), sizeof(m_VdpRegister));
    stream.write(reinterpret_cast<const char*> (&m_VdpBuffer), sizeof(m_VdpBuffer));
    stream.write(reinterpret_cast<const char*> (&m_VdpAddress), sizeof(m_VdpAddress));
    stream.write(reinterpret_cast<const char*> (&m_iCycleCounter), sizeof(m_iCycleCounter));
    stream.write(reinterpret_cast<const char*> (&m_VdpStatus), sizeof(m_VdpStatus));
    stream.write(reinterpret_cast<const char*> (&m_iLinesPerFrame), sizeof(m_iLinesPerFrame));
    stream.write(reinterpret_cast<const char*> (&m_LineEvents), sizeof(m_LineEvents));
    stream.write(reinterpret_cast<const char*> (&m_iRenderLine), sizeof(m_iRenderLine));
    stream.write(reinterpret_cast<const char*> (&m_bPAL), sizeof(m_bPAL));
    stream.write(reinterpret_cast<const char*> (&m_iMode), sizeof(m_iMode));
    stream.write(reinterpret_cast<const char*> (&m_Timing), sizeof(m_Timing));
    stream.write(reinterpret_cast<const char*> (&m_bDisplayEnabled), sizeof(m_bDisplayEnabled));
    stream.write(reinterpret_cast<const char*> (&m_bSpriteOvrRequest), sizeof(m_bSpriteOvrRequest));
}

void TMS9918A::LoadState(std::istream& stream, u32 version)
{
    UNUSED(version);
    stream.read(reinterpret_cast<char*> (m_pInfoBuffer), GC_RESOLUTION_WIDTH * GC_LINES_PER_FRAME_PAL);
    stream.read(reinterpret_cast<char*> (m_pVdpVRAM), 0x4000);
    stream.read(reinterpret_cast<char*> (&m_bFirstByteInSequence), sizeof(m_bFirstByteInSequence));
    stream.read(reinterpret_cast<char*> (m_VdpRegister), sizeof(m_VdpRegister));
    stream.read(reinterpret_cast<char*> (&m_VdpBuffer), sizeof(m_VdpBuffer));
    stream.read(reinterpret_cast<char*> (&m_VdpAddress), sizeof(m_VdpAddress));
    stream.read(reinterpret_cast<char*> (&m_iCycleCounter), sizeof(m_iCycleCounter));
    stream.read(reinterpret_cast<char*> (&m_VdpStatus), sizeof(m_VdpStatus));
    stream.read(reinterpret_cast<char*> (&m_iLinesPerFrame), sizeof(m_iLinesPerFrame));
    stream.read(reinterpret_cast<char*> (&m_LineEvents), sizeof(m_LineEvents));
    stream.read(reinterpret_cast<char*> (&m_iRenderLine), sizeof(m_iRenderLine));
    stream.read(reinterpret_cast<char*> (&m_bPAL), sizeof(m_bPAL));
    stream.read(reinterpret_cast<char*> (&m_iMode), sizeof(m_iMode));
    stream.read(reinterpret_cast<char*> (&m_Timing), sizeof(m_Timing));
    stream.read(reinterpret_cast<char*> (&m_bDisplayEnabled), sizeof(m_bDisplayEnabled));
    stream.read(reinterpret_cast<char*> (&m_bSpriteOvrRequest), sizeof(m_bSpriteOvrRequest));

    m_VdpAddress &= 0x3FFF;
    m_VdpRegister[2] &= 0x0F;
    m_VdpRegister[4] &= 0x07;

    if ((m_iLinesPerFrame < 1) || (m_iLinesPerFrame > GC_LINES_PER_FRAME_PAL))
        m_iLinesPerFrame = m_bPAL ? GC_LINES_PER_FRAME_PAL : GC_LINES_PER_FRAME_NTSC;

    if ((m_iRenderLine < 0) || (m_iRenderLine >= m_iLinesPerFrame))
        m_iRenderLine = 0;
}

bool TMS9918A::IsF18AHardware() const
{
    return false;
}

int TMS9918A::GetScreenWidth() const
{
    return GC_RESOLUTION_WIDTH;
}

int TMS9918A::GetScreenHeight() const
{
    return GC_RESOLUTION_HEIGHT;
}
