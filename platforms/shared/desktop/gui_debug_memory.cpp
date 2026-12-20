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

#define GUI_DEBUG_MEMORY_IMPORT
#include "gui_debug_memory.h"

#include "gearcoleco.h"
#include "Adam.h"
#include "imgui.h"
#include "gui_debug_memeditor.h"
#include "gui_debug_constants.h"
#include "gui_filedialogs.h"
#include "config.h"
#include "gui.h"
#include "emu.h"
#include "hotkeys.h"

static MemEditor mem_edit[MEMORY_EDITOR_MAX];
static_assert(config_memory_editor_count == MEMORY_EDITOR_MAX,
    "Memory editor configuration count must match memory areas");
static int mem_edit_select = -1;
static bool reveal_memory = false;
static int current_mem_edit = 0;
static char set_value_buffer[5] = { };
static const int DEBUG_MEMORY_MAX_SETTINGS_RECORDS = 0x10000;

static void memory_editor_menu(void);
static void draw_tabs(void);
static void draw_single_tab(int i);
static bool adam_mapped_read(int address, u8* value, void* user_data);
static bool adam_mapped_write(int address, u8 value, void* user_data);
static bool adam_mapped_can_write(int address, void* user_data);
static const char* adam_memory_source_name(Adam::MemorySource source);
static bool memory_settings_read_data(std::istream& stream, void* data, size_t size);
static bool memory_settings_read_count(std::istream& stream, int& count, size_t record_size);
static bool memory_settings_read_editor(std::istream& stream, std::vector<MemEditor::Bookmark>& bookmarks,
    std::vector<MemEditor::Watch>& watches, u32& total_records);

void gui_debug_memory_init(void)
{
    gui_debug_memory_reset();
    gui_debug_memory_apply_settings();
}

void gui_debug_memory_apply_settings(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        MemEditor::Options options;
        options.bytes_per_row = config_debug.mem_editor_bytes_per_row[i];
        options.preview_data_type = config_debug.mem_editor_preview_data_type[i];
        options.preview_endianess = config_debug.mem_editor_preview_endianess[i];
        options.uppercase_hex = config_debug.mem_editor_uppercase_hex[i];
        options.gray_out_zeros = config_debug.mem_editor_gray_out_zeros[i];
        mem_edit[i].SetOptions(options);
    }
}

void gui_debug_memory_destroy(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        MemEditor::Options options = mem_edit[i].GetOptions();
        config_debug.mem_editor_bytes_per_row[i] = options.bytes_per_row;
        config_debug.mem_editor_preview_data_type[i] = options.preview_data_type;
        config_debug.mem_editor_preview_endianess[i] = options.preview_endianess;
        config_debug.mem_editor_uppercase_hex[i] = options.uppercase_hex;
        config_debug.mem_editor_gray_out_zeros[i] = options.gray_out_zeros;
    }
}

void gui_debug_memory_reset(void)
{
    mem_edit_select = -1;
    reveal_memory = false;
    GearcolecoCore* core = emu_get_core();
    Memory* memory = core->GetMemory();
    Cartridge* cart = core->GetCartridge();
    Video* video = core->GetVideo();
    Adam* adam = core->GetAdam();

    mem_edit[MEMORY_EDITOR_BIOS].Reset("BIOS", memory->GetBios(), 0x2000, 0x0000);
    mem_edit[MEMORY_EDITOR_RAM].Reset("RAM", memory->GetRam(), 0x0400, 0x6000);
    mem_edit[MEMORY_EDITOR_SGM_RAM].Reset("SGM RAM", memory->GetSGMRam(), 0x8000, 0x0000);
    mem_edit[MEMORY_EDITOR_VRAM].Reset("VRAM", video->GetVRAM(), 0x4000, 0x0000);

    mem_edit[MEMORY_EDITOR_ROM].Reset("ROM", cart->GetROM(), cart->GetROMSize(), 0x0000);

    mem_edit[MEMORY_EDITOR_ADAM_MAPPED].Reset("CPU MAP", 0x10000, adam_mapped_read, adam_mapped_write, adam_mapped_can_write, adam);
    mem_edit[MEMORY_EDITOR_ADAM_RAM].Reset("ADAM RAM", adam->GetMainRAM(), Adam::kMainRAMSize, 0x0000);
}

void gui_debug_window_memory(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        mem_edit[i].SetGuiFont(gui_roboto_font);
        mem_edit[i].BookMarkPopup();
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 8.0f);
    ImGui::SetNextWindowPos(ImVec2(60, 60), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(670, 330), ImGuiCond_FirstUseEver);

    if (reveal_memory)
    {
        reveal_memory = false;
        ImGui::SetNextWindowCollapsed(false);
        ImGui::SetNextWindowFocus();
    }

    ImGui::Begin("Memory Editor", &config_debug.show_memory, ImGuiWindowFlags_MenuBar);

    memory_editor_menu();

    GearcolecoCore* core = emu_get_core();
    ImGui::PushFont(gui_default_font);
    if (core->GetMachine() == GC_MACHINE_ADAM)
    {
        Adam* adam = core->GetAdam();
        ImGui::TextColored(green, "  MIOC: ");ImGui::SameLine();
        ImGui::Text("$%02X", adam->GetMIOC());ImGui::SameLine();
        ImGui::TextColored(cyan, "  CONTROL: ");ImGui::SameLine();
        ImGui::Text("$%02X", adam->GetControl());ImGui::SameLine();
        ImGui::TextColored(cyan, "  LOWER: ");ImGui::SameLine();
        ImGui::Text("%s", adam_memory_source_name(adam->GetMemorySource(0x0000)));ImGui::SameLine();
        ImGui::TextColored(cyan, "  UPPER: ");ImGui::SameLine();
        ImGui::Text("%s", adam_memory_source_name(adam->GetMemorySource(0x8000)));
    }
    else
    {
        Memory* memory = core->GetMemory();
        ImGui::TextColored(green, "  BANK: ");ImGui::SameLine();
        ImGui::TextColored(cyan, "ROM");ImGui::SameLine();
        ImGui::Text("$%02X", memory->GetRomBank());ImGui::SameLine();
        ImGui::TextColored(cyan, "  SGM Upper");ImGui::SameLine();
        ImGui::Text("%s", memory->IsSGMUpperEnabled() ? "ON" : "OFF");ImGui::SameLine();
        ImGui::TextColored(cyan, "  SGM Lower");ImGui::SameLine();
        ImGui::Text("%s", memory->IsSGMLowerEnabled() ? "ON" : "OFF");
    }
    ImGui::PopFont();

    if (ImGui::BeginTabBar("##memory_tabs", ImGuiTabBarFlags_None))
    {
        draw_tabs();
        ImGui::EndTabBar();
    }

    ImGui::End();
    ImGui::PopStyleVar();
}

void gui_debug_memory_search_window(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        ImGui::PushFont(gui_default_font);
        mem_edit[i].DrawSearchWindow();
        ImGui::PopFont();
    }
}

void gui_debug_memory_find_bytes_window(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        ImGui::PushFont(gui_default_font);
        mem_edit[i].DrawFindBytesWindow();
        ImGui::PopFont();

        if (mem_edit[i].ConsumeShowRequest())
        {
            config_debug.show_memory = true;
            mem_edit_select = i;
        }
    }
}

void gui_debug_memory_watches_window(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        mem_edit[i].SetGuiFont(gui_roboto_font);
        mem_edit[i].WatchPopup();
        ImGui::PushFont(gui_default_font);
        mem_edit[i].DrawWatchWindow();
        ImGui::PopFont();
    }
}

void gui_debug_memory_step_frame(void)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        mem_edit[i].StepFrame();
    }
}

void gui_debug_memory_copy(void)
{
    mem_edit[current_mem_edit].Copy();
}

void gui_debug_memory_paste(void)
{
    mem_edit[current_mem_edit].Paste();
}

void gui_debug_memory_select_all(void)
{
    mem_edit[current_mem_edit].SelectAll();
}

void gui_debug_memory_goto(int editor, int address)
{
    reveal_memory = true;
    config_debug.show_memory = true;
    mem_edit_select = editor;
    mem_edit[mem_edit_select].JumpToAddress(address);
}

void gui_debug_memory_save_dump(const char* file_path, bool binary)
{
    if (binary)
        mem_edit[current_mem_edit].SaveToBinaryFile(file_path);
    else
        mem_edit[current_mem_edit].SaveToTextFile(file_path);
}

void gui_debug_memory_load_dump(const char* file_path)
{
    mem_edit[current_mem_edit].LoadFromBinaryFile(file_path);
}

static void draw_tabs(void)
{
    GearcolecoCore* core = emu_get_core();
    Cartridge* cart = core->GetCartridge();
    if (core->GetMachine() == GC_MACHINE_ADAM)
    {
        draw_single_tab(MEMORY_EDITOR_ADAM_MAPPED);
        draw_single_tab(MEMORY_EDITOR_ADAM_RAM);
        draw_single_tab(MEMORY_EDITOR_VRAM);
        if (IsValidPointer(cart->GetROM()))
            draw_single_tab(MEMORY_EDITOR_ROM);
    }
    else
    {
        Memory* memory = core->GetMemory();
        if (memory->IsBiosLoaded())
            draw_single_tab(MEMORY_EDITOR_BIOS);
        draw_single_tab(MEMORY_EDITOR_RAM);
        draw_single_tab(MEMORY_EDITOR_SGM_RAM);
        draw_single_tab(MEMORY_EDITOR_VRAM);
        if (IsValidPointer(cart->GetROM()))
            draw_single_tab(MEMORY_EDITOR_ROM);
    }
}

static void draw_single_tab(int i)
{
    if (ImGui::BeginTabItem(mem_edit[i].GetTitle(), NULL, mem_edit_select == i ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None))
    {
        ImGui::PushFont(gui_default_font);
        if (mem_edit_select == i)
            mem_edit_select = -1;
        current_mem_edit = i;
        mem_edit[i].Draw();
        ImGui::PopFont();
        ImGui::EndTabItem();
    }
}

static void memory_editor_menu(void)
{
    ImGui::BeginMenuBar();

    if (ImGui::BeginMenu("File"))
    {
        if (ImGui::MenuItem("Save Memory As Text..."))
        {
            gui_file_dialog_save_memory_dump(false);
        }

        if (ImGui::MenuItem("Save Memory As Binary..."))
        {
            gui_file_dialog_save_memory_dump(true);
        }

        if (ImGui::MenuItem("Load Memory From Binary..."))
        {
            gui_file_dialog_load_memory_dump();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit"))
    {
        if (ImGui::MenuItem("Copy", HOTKEY_PRIMARY_LABEL "C"))
        {
            gui_debug_memory_copy();
        }

        if (ImGui::MenuItem("Paste", HOTKEY_PRIMARY_LABEL "V"))
        {
            gui_debug_memory_paste();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Selection"))
    {
        if (ImGui::MenuItem("Select All", HOTKEY_PRIMARY_LABEL "A"))
        {
            mem_edit[current_mem_edit].SelectAll();
        }

        if (ImGui::MenuItem("Clear Selection"))
        {
            mem_edit[current_mem_edit].ClearSelection();
        }

        if (ImGui::BeginMenu("Set value"))
        {
            ImVec2 character_size = ImGui::CalcTextSize("X");
            int word_bytes = mem_edit[current_mem_edit].GetWordBytes();
            ImGui::SetNextItemWidth(((word_bytes * 2) + 1) * character_size.x);
            if (ImGui::InputTextWithHint("##set_value", word_bytes == 1 ? "XX" : "XXXX", set_value_buffer, IM_ARRAYSIZE(set_value_buffer), ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase))
            {
                u16 value = 0;
                if (parse_hex_string(set_value_buffer, strlen(set_value_buffer), &value))
                {
                    mem_edit[current_mem_edit].SetValueToSelection((int)value);
                    set_value_buffer[0] = 0;
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Set!", ImVec2(40, 0)))
            {
                u16 value = 0;
                if (parse_hex_string(set_value_buffer, strlen(set_value_buffer), &value))
                {
                    mem_edit[current_mem_edit].SetValueToSelection((int)value);
                    set_value_buffer[0] = 0;
                }
            }
            ImGui::EndMenu();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Bookmarks"))
    {
        if (ImGui::MenuItem("Add Bookmark"))
        {
            mem_edit[current_mem_edit].AddBookmark();
        }

        if (ImGui::MenuItem("Clear All"))
        {
            mem_edit[current_mem_edit].RemoveBookmarks();
        }

        std::vector<MemEditor::Bookmark>* bookmarks = mem_edit[current_mem_edit].GetBookmarks();

        if (bookmarks->size() > 0)
            ImGui::Separator();

        for (long unsigned int i = 0; i < bookmarks->size(); i++)
        {
            MemEditor::Bookmark* bookmark = &(*bookmarks)[i];

            char label[80];
            snprintf(label, 80, "$%04X: %s", bookmark->address, bookmark->name);

            if (ImGui::MenuItem(label))
            {
                mem_edit[current_mem_edit].JumpToAddress(bookmark->address);
            }
        }

        ImGui::EndMenu();
    }

    char label[64];

    if (ImGui::BeginMenu("Watches"))
    {
        snprintf(label, 64, "Open %s Watch Window", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].OpenWatchWindow();
        }

        snprintf(label, 64, "Add %s Watch", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].AddWatch();
        }

        snprintf(label, 64, "Clear All %s Watches", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].RemoveWatches();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Search"))
    {
        snprintf(label, 64, "Open %s Search Window", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].OpenSearchWindow();
        }

        snprintf(label, 64, "Find Bytes in %s...", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].OpenFindBytes();
        }

        snprintf(label, 64, "Find Text in %s...", mem_edit[current_mem_edit].GetTitle());
        if (ImGui::MenuItem(label))
        {
            mem_edit[current_mem_edit].OpenFindText();
        }

        ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
}

bool gui_debug_memory_select_range(int editor, int start_address, int end_address)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return false;

    if (!mem_edit[editor].SetSelection(start_address, end_address))
        return false;

    config_debug.show_memory = true;
    mem_edit_select = editor;
    mem_edit[editor].ScrollToAddress(start_address);

    return true;
}

void gui_debug_memory_set_selection_value(int editor, u8 value)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return;

    mem_edit[editor].SetValueToSelection(value);
}

void gui_debug_memory_add_bookmark(int editor, int address, const char* name)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return;

    std::vector<MemEditor::Bookmark>* bookmarks = mem_edit[editor].GetBookmarks();
    MemEditor::Bookmark bookmark;
    bookmark.address = address;

    if (name && strlen(name) > 0)
    {
        snprintf(bookmark.name, sizeof(bookmark.name), "%s", name);
    }
    else
    {
        snprintf(bookmark.name, sizeof(bookmark.name), "Bookmark_%04X", address);
    }

    bookmarks->push_back(bookmark);
}

void gui_debug_memory_remove_bookmark(int editor, int address)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return;

    std::vector<MemEditor::Bookmark>* bookmarks = mem_edit[editor].GetBookmarks();

    for (std::vector<MemEditor::Bookmark>::iterator it = bookmarks->begin(); it != bookmarks->end(); ++it)
    {
        if (it->address == address)
        {
            bookmarks->erase(it);
            break;
        }
    }
}

bool gui_debug_memory_add_watch(int editor, int address, const char* notes, int size)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return false;

    int size_index = 0;
    switch (size)
    {
        case 8: size_index = 0; break;
        case 16: size_index = 1; break;
        case 24: size_index = 2; break;
        case 32: size_index = 3; break;
        default: size_index = 0; break;
    }

    return mem_edit[editor].AddWatchDirect(address, notes, size_index);
}

void gui_debug_memory_remove_watch(int editor, int address)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return;

    std::vector<MemEditor::Watch>* watches = mem_edit[editor].GetWatches();

    for (std::vector<MemEditor::Watch>::iterator it = watches->begin(); it != watches->end(); ++it)
    {
        if (it->address == address)
        {
            watches->erase(it);
            break;
        }
    }
}

int gui_debug_memory_get_bookmarks(int editor, void** bookmarks_ptr)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        *bookmarks_ptr = NULL;
        return 0;
    }

    std::vector<MemEditor::Bookmark>* bookmarks = mem_edit[editor].GetBookmarks();
    *bookmarks_ptr = (void*)bookmarks;
    return (int)bookmarks->size();
}

int gui_debug_memory_get_watches(int editor, void** watches_ptr)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        *watches_ptr = NULL;
        return 0;
    }

    std::vector<MemEditor::Watch>* watches = mem_edit[editor].GetWatches();
    *watches_ptr = (void*)watches;
    return (int)watches->size();
}

void gui_debug_memory_get_selection(int editor, int* start, int* end)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        *start = -1;
        *end = -1;
        return;
    }

    mem_edit[editor].GetSelection(start, end);
}

void gui_debug_memory_search_capture(int editor)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return;

    mem_edit[editor].SearchCapture();
}

int gui_debug_memory_search(int editor, int op, int compare_type, int compare_value, int data_type, void** results_ptr)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
    {
        *results_ptr = NULL;
        return 0;
    }

    int count = mem_edit[editor].PerformSearch(op, compare_type, compare_value, data_type);
    std::vector<MemEditor::Search>* results = mem_edit[editor].GetSearchResults();
    *results_ptr = (void*)results;
    return count;
}

int gui_debug_memory_find(int editor, const char* value, bool text, bool case_sensitive, int* out_addresses, int max_results)
{
    if (editor < 0 || editor >= MEMORY_EDITOR_MAX)
        return 0;

    return mem_edit[editor].FindSequence(value, text, case_sensitive, out_addresses, max_results);
}

void gui_debug_memory_save_settings(std::ostream& stream)
{
    for (int i = 0; i < MEMORY_EDITOR_MAX; i++)
    {
        mem_edit[i].SaveSettings(stream);
    }
}

bool gui_debug_memory_load_settings(std::istream& stream, int editor_count)
{
    std::vector<MemEditor::Bookmark> bookmarks[MEMORY_EDITOR_MAX];
    std::vector<MemEditor::Watch> watches[MEMORY_EDITOR_MAX];
    u32 total_records = 0;

    if ((editor_count < 0) || (editor_count > MEMORY_EDITOR_MAX))
        return false;

    for (int i = 0; i < editor_count; i++)
    {
        if (!memory_settings_read_editor(stream, bookmarks[i], watches[i], total_records))
            return false;
    }

    for (int i = 0; i < editor_count; i++)
    {
        mem_edit[i].GetBookmarks()->swap(bookmarks[i]);
        mem_edit[i].GetWatches()->swap(watches[i]);
    }

    return true;
}

static bool adam_mapped_read(int address, u8* value, void* user_data)
{
    Adam* adam = static_cast<Adam*>(user_data);

    if (!IsValidPointer(adam) || !IsValidPointer(value) || (address < 0) || (address > 0xFFFF))
        return false;

    *value = adam->DebugReadMemory((u16)address);
    return true;
}

static bool adam_mapped_write(int address, u8 value, void* user_data)
{
    Adam* adam = static_cast<Adam*>(user_data);
    return IsValidPointer(adam) && (address >= 0) && (address <= 0xFFFF) && adam->DebugWriteMemory((u16)address, value);
}

static bool adam_mapped_can_write(int address, void* user_data)
{
    Adam* adam = static_cast<Adam*>(user_data);
    return IsValidPointer(adam) && (address >= 0) && (address <= 0xFFFF) && adam->CanWriteMemory((u16)address);
}

static const char* adam_memory_source_name(Adam::MemorySource source)
{
    switch (source)
    {
        case Adam::MemorySourceRAM: return "RAM";
        case Adam::MemorySourceOS7: return "OS-7";
        case Adam::MemorySourceEOS: return "EOS";
        case Adam::MemorySourceSmartWriter: return "SMARTWRITER";
        case Adam::MemorySourceCartridge: return "CARTRIDGE";
        default: return "OPEN";
    }
}

static bool memory_settings_read_data(std::istream& stream, void* data, size_t size)
{
    stream.read((char*)data, (std::streamsize)size);
    return !stream.fail() && stream.gcount() == (std::streamsize)size;
}

static bool memory_settings_read_count(std::istream& stream, int& count, size_t record_size)
{
    if (!memory_settings_read_data(stream, &count, sizeof(count)))
        return false;

    if (count < 0 || count > DEBUG_MEMORY_MAX_SETTINGS_RECORDS || record_size == 0)
        return false;

    std::streampos position = stream.tellg();
    if (position == std::streampos(-1))
        return false;

    stream.seekg(0, std::ios::end);
    std::streampos end = stream.tellg();
    if (end == std::streampos(-1))
        return false;

    stream.seekg(position);
    if (stream.fail() || end < position)
        return false;

    u64 remaining = (u64)(end - position);
    return (u64)count <= remaining / record_size;
}

static bool memory_settings_read_editor(std::istream& stream, std::vector<MemEditor::Bookmark>& bookmarks,
    std::vector<MemEditor::Watch>& watches, u32& total_records)
{
    MemEditor::Bookmark bookmark = {};
    size_t bookmark_size = sizeof(bookmark.address) + sizeof(bookmark.name);
    int bookmark_count = 0;
    if (!memory_settings_read_count(stream, bookmark_count, bookmark_size) ||
        (u32)bookmark_count > DEBUG_MEMORY_MAX_SETTINGS_RECORDS - total_records)
        return false;

    total_records += (u32)bookmark_count;
    bookmarks.reserve((size_t)bookmark_count);

    for (int i = 0; i < bookmark_count; i++)
    {
        MemEditor::Bookmark item = {};
        if (!memory_settings_read_data(stream, &item.address, sizeof(item.address)) ||
            !memory_settings_read_data(stream, item.name, sizeof(item.name)))
            return false;

        item.name[sizeof(item.name) - 1] = 0;
        bookmarks.push_back(item);
    }

    MemEditor::Watch watch = {};
    size_t watch_size = sizeof(watch.address) + sizeof(watch.notes) + sizeof(watch.size) + sizeof(watch.format);
    int watch_count = 0;

    if (!memory_settings_read_count(stream, watch_count, watch_size) ||
        (u32)watch_count > DEBUG_MEMORY_MAX_SETTINGS_RECORDS - total_records)
        return false;

    total_records += (u32)watch_count;
    watches.reserve((size_t)watch_count);
    for (int i = 0; i < watch_count; i++)
    {
        MemEditor::Watch item = {};
        if (!memory_settings_read_data(stream, &item.address, sizeof(item.address)) ||
            !memory_settings_read_data(stream, item.notes, sizeof(item.notes)) ||
            !memory_settings_read_data(stream, &item.size, sizeof(item.size)) ||
            !memory_settings_read_data(stream, &item.format, sizeof(item.format)))
            return false;

        item.notes[sizeof(item.notes) - 1] = 0;
        watches.push_back(item);
    }

    return true;
}
