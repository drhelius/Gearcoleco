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

#ifndef MCP_DEBUG_ADAPTER_H
#define MCP_DEBUG_ADAPTER_H

#include <vector>
#include <string>
#include "json.hpp"
#include "gearcoleco.h"
#include "../gui_debug_memory.h"

using json = nlohmann::json;

struct MemoryAreaInfo
{
    int id;
    std::string name;
    u32 size;
    u32 display_base;
    u8* data;
    bool virtual_area;
};

struct BreakpointInfo
{
    bool enabled;
    u16 address1;
    u16 address2;
    bool read;
    bool write;
    bool execute;
    bool range;
    std::string type_name;
};

struct DisasmLine
{
    u32 address;
    u8 bank;
    std::string name;
    std::string bytes;
    std::string segment;
    int size;
    bool jump;
    u16 jump_address;
    bool subroutine;
    int irq;
};

class DebugAdapter
{
public:
    DebugAdapter(GearcolecoCore* core)
    {
        m_core = core;
    }

    // Execution control
    void Pause();
    void Resume();
    json PauseEmulation(const json& paused);
    void StepInto();
    void StepOver();
    void StepOut();
    void StepFrame(int frames = 1);
    json Reset(const json& stop_at_start);
    void OverrideStart(const json& stop_at_start);
    void FinishStart(const json& stop_at_start, json& result);
    json GetDebugStatus();
    json RunToAddress(u16 address);

    // Breakpoints
    void SetBreakpoint(u16 address, int type, bool read, bool write, bool execute);
    void SetBreakpointRange(u16 start_address, u16 end_address, int type, bool read, bool write, bool execute);
    void ClearBreakpointByAddress(u16 address, int type, u16 end_address = 0);
    std::vector<BreakpointInfo> ListBreakpoints();

    // Registers
    void SetRegister(const std::string& name, u32 value);

    // Memory areas (matching debugger memory editor)
    std::vector<MemoryAreaInfo> ListMemoryAreas();
    std::vector<u8> ReadMemoryArea(int area, u32 offset, size_t size);
    size_t WriteMemoryArea(int area, u32 offset, const std::vector<u8>& data);

    // Disassembly (using existing disassembler records)
    std::vector<DisasmLine> GetDisassembly(u16 start_address, u16 end_address, int bank = -1, bool resolve_symbols = false);

    // Chip status info
    json GetZ80Status();
    json GetVDPRegisters();
    json GetVDPStatus();
    json GetPSGStatus();
    json GetAY8910Status();
    json GetScreenshot();
    json StartVideoRecording(const std::string& file_path, int scale, const std::string& aspect_ratio, const std::string& quality);
    json StopVideoRecording();
    json ListSprites();
    json GetSpriteImage(int sprite_index, bool checkerboard);

    // Media and state management
    json GetMediaInfo();
    json GetAdamStatus();
    json GetAdamNetStatus();
    json ListAdamMedia();
    json GetAdamPrinterOutput();
    json ClearAdamPrinterOutput();
    json ListRecentMedia();
    json StartLoadMedia(const std::string& file_path);
    bool IsMediaLoading() const;
    json FinishLoadMedia(const std::string& file_path);
    json StartAdam(const json& stop_at_start);
    json LoadBios(const std::string& file_path, GC_AdamFirmware firmware);
    json ListSaveStateSlots();
    json SelectSaveStateSlot(int slot);
    json SaveState();
    json LoadState();
    json SaveStateFile(const std::string& file_path);
    json LoadStateFile(const std::string& file_path);
    json SetFastForwardSpeed(int speed);
    json ToggleFastForward(bool enabled);
    json GetRewindStatus();
    json RewindSeek(int snapshot);

    // Controller input
    json ControllerButton(int player, const std::string& button, const std::string& action);
    json AdamKeyboard(const std::string& key, const std::string& action);
    json GetKeyMap();
    json SetKeyBinding(const std::string& host, const std::string& keys);
    json SetKeyMapping(bool enabled);
    json HostKey(const std::string& key, const std::string& action);
    json SetKeyMapperOpen(bool open);
    json GetInputState();

    // Disassembler operations
    json AddDisassemblerBookmark(u16 address, const std::string& name);
    json RemoveDisassemblerBookmark(u16 address);
    json ListDisassemblerBookmarks();
    json AddSymbol(u8 bank, u16 address, const std::string& name);
    json RemoveSymbol(u8 bank, u16 address);
    json LoadSymbols(const std::string& file_path);
    json ListSymbols();
    json LookupSymbolByName(const std::string& name);
    json LookupSymbolAtAddress(u8 bank, u16 address);
    json ListCallStack();

    // Memory area operations
    json SelectMemoryRange(int area, int start_address, int end_address);
    json SetMemorySelectionValue(int area, u8 value);
    json GetMemorySelection(int area);
    json AddMemoryBookmark(int area, int address, const std::string& name);
    json RemoveMemoryBookmark(int area, int address);
    json ListMemoryBookmarks(int area);
    json AddMemoryWatch(int area, int address, const std::string& notes, int size);
    json RemoveMemoryWatch(int area, int address);
    json ListMemoryWatches(int area);
    json MemorySearchCapture(int area);
    json MemorySearch(int area, const std::string& op, const std::string& compare_type, int compare_value, const std::string& data_type);
    json MemoryFind(int area, const std::string& value, bool text, bool case_sensitive);

    // Tracing
    json GetTraceLog(s64 start, int count);
    json SetTraceLog(const json& arguments);
    json SetProfiler(const std::string& action);
    json GetProfilerData(const std::string& sort, int count, const std::string& filter);

private:
    GearcolecoCore* m_core;

    const char* GetBreakpointTypeName(int type);
    MemoryAreaInfo GetMemoryAreaInfo(int area);
};

#endif /* MCP_DEBUG_ADAPTER_H */
