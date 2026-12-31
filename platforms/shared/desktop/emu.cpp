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

#define EMU_IMPORT
#include "emu.h"
#include "emu_adam.h"

#include <thread>
#include <atomic>
#include <string.h>
#include <math.h>
#include <SDL3/SDL.h>
#include "gearcoleco.h"
#include "AdamMedia.h"
#include "F18A.h"
#include "sound_queue.h"
#include "config.h"
#include "rewind.h"
#include "runahead.h"
#include "video_recorder.h"
#include "ogl_renderer.h"
#include "events.h"
#include "gui_debug_trace_logger.h"
#include "gui_notifications.h"
#include "KeyMap.h"
#include "KeyMapper.h"
#include "mcp/mcp_manager.h"
#include "utils.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#if defined(_WIN32)
#define STBIW_WINDOWS_UTF8
#endif
#include "stb_image_write.h"

static GearcolecoCore* gearcoleco;
static McpManager* mcp_manager;
static s16* audio_buffer;
static bool host_audio_enabled;
static int emu_debug_halt_step_frames_pending;
static const int kDebugHaltStepMaxFrames = 4;
static Uint64 rewind_last_counter = 0;
static double rewind_pop_accumulator = 0.0;
static bool video_recording_output = false;
static std::string key_map_path;
static std::string global_key_map_path;
static SDL_Scancode key_map_built_in_keys[config_adam_key_count];
static bool key_map_built_in_valid = false;

u16* debug_background_buffer;
u16* debug_tile_buffer;
u16* debug_sprite_buffers[GC_MAX_SPRITES];
u16* debug_f18a_nametable_buffer;
u16* debug_f18a_pattern_buffer;
u16* debug_f18a_sprite_buffers[GC_MAX_SPRITES];

enum Loading_State
{
    Loading_State_None = 0,
    Loading_State_Loading,
    Loading_State_Finished
};

static bool debug_start_override = false;
static bool debug_start_override_paused = false;

static std::atomic<int> loading_state(Loading_State_None);
static std::thread loading_thread;
static bool loading_thread_active;
static bool loading_result;
static char loading_file_path[4096];
static bool loading_softpatching;
static Cartridge::ForceConfiguration loading_config;
static GC_Machine loading_machine;
static GC_Machine loading_detected_machine;
static int loading_adam_boot_mode;
static char loaded_content_path[4096];
static char loaded_debug_identity[1200];

static void save_ram(void);
static void load_ram(void);
static void reset_mcp_audio(void);
static void reset_buffers(void);
static void set_debug_start_state(void);
static void apply_video_config(void);
static const char* get_mapper(Cartridge::CartridgeTypes type);
static const char* get_configurated_dir(int option, const char* path);
static void init_debug(void);
static void destroy_debug(void);
static void update_debug(void);
static void update_debug_background_buffer(void);
static void update_debug_tile_buffer(void);
static void update_debug_sprite_buffers(void);
static void update_debug_f18a_nametable_buffer(void);
static void update_debug_f18a_pattern_buffer(void);
static void update_debug_f18a_sprite_buffers(void);
static void render_debug_sprite(u16* source, u8* destination);
static void draw_sprite_checkerboard(const u8* source, u8* destination, int width, int height, int cell_size);
static void debug_step_instruction(void);
static void get_video_recording_size(const GC_RuntimeInfo& runtime, int* width, int* height);
static void reset_rewind_timing(void);
static int get_rewind_pop_budget(void);
static void set_debug_identity(GC_Machine machine, const char* content_name);
static void update_key_map(void);
static void update_key_map_built_in(void);
static std::string get_key_map_path(std::string* title);
static std::string get_global_key_map_path(void);
static void load_key_map_layer(GC_KeyMapLayer layer, const std::string& path);
static void save_key_map_layer(GC_KeyMapLayer layer, const std::string& path);
static void save_key_map(void);

bool emu_init(bool host_audio)
{
    emu_frame_buffer = new u8[EMU_FRAME_BUFFER_SIZE];
    audio_buffer = new s16[GC_AUDIO_BUFFER_SIZE];

    init_debug();
    reset_buffers();

    gearcoleco = new GearcolecoCore();
    gearcoleco->Init();

    mcp_manager = new McpManager();
    mcp_manager->Init(gearcoleco);

    host_audio_enabled = host_audio;
    if (host_audio_enabled)
        sound_queue_init();
    rewind_init();
    runahead_init();

    emu_audio_sync = true;
    emu_audio_rate_control = false;
    emu_audio_ratio = 1.0f;
    emu_debug_disable_breakpoints = false;
    emu_debug_irq_breakpoints = false;
    emu_debug_command = Debug_Command_None;
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_pc_changed = false;
    emu_debug_step_frames_pending = 0;
    emu_frame_counter = 0;
    emu_video_frame_counter = 0;
    emu_debug_tile_color_mode = true;
    emu_debug_sprite_patterns_16 = true;
    emu_debug_f18a_layer = 0;
    emu_debug_f18a_pattern_palette = 0;
    loaded_content_path[0] = '\0';
    loaded_debug_identity[0] = '\0';

    emu_adam_init();

    for (int i = 0; i < 5; i++)
    {
        emu_savestates[i].rom_name[0] = 0;
        InitPointer(emu_savestates_screenshots[i].data);
        emu_savestates_screenshots[i].size = 0;
        emu_savestates_screenshots[i].width = 0;
        emu_savestates_screenshots[i].height = 0;
    }

    return true;
}

void emu_destroy(void)
{
    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }
    loading_state.store(Loading_State_None);

    emu_stop_video_recording();
    save_ram();

    gearcoleco->GetKeyMapper()->Close();
    save_key_map();

    if (!emu_flush_adam_media())
        Error("Unable to flush one or more ADAM working copies during shutdown");

    SafeDelete(mcp_manager);
    rewind_destroy();
    runahead_destroy();
    SafeDeleteArray(audio_buffer);
    sound_queue_destroy();
    SafeDelete(gearcoleco);
    SafeDeleteArray(emu_frame_buffer);
    destroy_debug();

    for (int i = 0; i < 5; i++)
        SafeDeleteArray(emu_savestates_screenshots[i].data);
}

static void load_media_thread_func(void)
{
    EmuDesktopContent content;
    if (!emu_adam_classify_content(loading_file_path, loading_machine, &content))
    {
        loading_result = false;
        loading_state.store(Loading_State_Finished);
        return;
    }

    GC_Machine machine = loading_machine;

    if (machine == GC_MACHINE_AUTO)
        machine = content.type == EmuDesktopContentCartridge ? GC_MACHINE_COLECOVISION : GC_MACHINE_ADAM;

    loading_detected_machine = machine;

    if (machine == GC_MACHINE_ADAM)
    {
        loading_result = emu_adam_load_content(&content, loading_file_path, loading_adam_boot_mode, &loading_config, loading_softpatching);

        if (loading_result)
        {
            strncpy_fit(loaded_content_path, loading_file_path, sizeof(loaded_content_path));
            set_debug_identity(machine, content.entry_name);
        }
    }
    else if (content.type != EmuDesktopContentCartridge)
    {
        Error("ADAM media cannot be loaded while ColecoVision is selected");
        loading_result = false;
    }
    else
    {
        loading_result = gearcoleco->LoadROMFromBuffer(content.data, (int)content.size, &loading_config, content.source_path, loading_softpatching, content.entry_name);

        if (loading_result)
        {
            emu_adam_clear_host_media();
            strncpy_fit(loaded_content_path, loading_file_path, sizeof(loaded_content_path));
            set_debug_identity(machine, content.entry_name);
        }
    }

    emu_adam_destroy_content(&content);
    loading_state.store(Loading_State_Finished);
}

bool emu_load_media_async(const char* file_path, Cartridge::ForceConfiguration config)
{
    if (loading_state.load() != Loading_State_None)
        return false;

    if (!IsValidPointer(file_path) || (file_path[0] == '\0'))
        return false;

    if (!emu_flush_adam_media())
    {
        Error("Unable to flush dirty ADAM media; current content was kept loaded");
        return false;
    }

    gui_debug_trace_logger_reset("media_change");

    emu_debug_command = Debug_Command_None;
    reset_buffers();
    save_ram();

    strncpy(loading_file_path, file_path, sizeof(loading_file_path) - 1);
    loading_file_path[sizeof(loading_file_path) - 1] = '\0';
    loading_result = false;
    loading_softpatching = config_emulator.softpatching;
    loading_config = config;
    gearcoleco->SetAdamRegion(config.region);
    loading_machine = (GC_Machine)config_emulator.machine;
    loading_detected_machine = GC_MACHINE_AUTO;
    loading_adam_boot_mode = config_emulator.adam_boot_mode;
    emu_adam_prepare_load();
    gearcoleco->SetVideoChip((GC_VideoChip)config_video.video_chip);
    loading_state.store(Loading_State_Loading);
    if (loading_thread_active)
        loading_thread.join();
    loading_thread = std::thread(load_media_thread_func);
    loading_thread_active = true;
    return true;
}

bool emu_is_media_loading(void)
{
    return loading_state.load() == Loading_State_Loading;
}

bool emu_is_busy(void)
{
    return loading_state.load() != Loading_State_None;
}

GC_Machine emu_get_last_load_machine(void)
{
    return loading_detected_machine;
}

bool emu_get_last_load_result(void)
{
    return loading_state.load() == Loading_State_None && loading_result;
}

static void apply_video_config(void)
{
    emu_set_overscan(config_debug.debug ? config_debug.overscan : config_video.overscan);
    emu_video_no_sprite_limit(config_video.sprite_limit);
    if (config_video.palette == 2)
        emu_palette(config_video.color);
    else
        emu_predefined_palette(config_video.palette);
}

bool emu_finish_media_loading(void)
{
    if (loading_state.load() != Loading_State_Finished)
        return false;

    if (loading_thread_active)
    {
        loading_thread.join();
        loading_thread_active = false;
    }

    loading_state.store(Loading_State_None);

    if (!loading_result)
        return false;

    emu_audio_reset();
    apply_video_config();
    load_ram();

    if (config_debug.debug && (config_debug.dis_look_ahead_count > 0))
        gearcoleco->GetProcessor()->DisassembleAhead(config_debug.dis_look_ahead_count);

    update_savestates_data();
    rewind_reset();
    runahead_reset();
    set_debug_start_state();

    return true;
}


bool emu_start_adam(const char* const* media_paths)
{
    if ((loading_state.load() != Loading_State_None) || !emu_flush_adam_media())
        return false;

    gearcoleco->SetVideoChip((GC_VideoChip)config_video.video_chip);
    gearcoleco->SetAdamRegion(config_emulator.region == 2 ? Cartridge::CartridgePAL :
        (config_emulator.region == 1 ? Cartridge::CartridgeNTSC : Cartridge::CartridgeUnknownRegion));

    bool keep_media = gearcoleco->GetMachine() == GC_MACHINE_ADAM && !gearcoleco->IsReady() && !media_paths;

    emu_adam_prepare_load();

    if (!emu_adam_load_firmware())
        return false;

    if (!keep_media)
    {
        if (!emu_adam_prepare_session(media_paths))
            return false;

        save_ram();
        gearcoleco->UnloadContent();
        emu_adam_clear_host_media();

        loaded_content_path[0] = '\0';

        if (media_paths)
        {
            for (int i = 0; i < GC_ADAM_MEDIA_SLOT_COUNT; i++)
            {
                if (media_paths[i] && media_paths[i][0])
                {
                    strncpy_fit(loaded_content_path, media_paths[i], sizeof(loaded_content_path));
                    break;
                }
            }
        }

        if (!emu_adam_commit_session())
            return false;
    }

    reset_buffers();

    if (!gearcoleco->StartAdam(GC_ADAM_BOOT_COMPUTER))
        return false;

    if (keep_media)
        load_ram();

    events_sync_input();

    set_debug_identity(GC_MACHINE_ADAM, loaded_content_path[0] ? get_filename(loaded_content_path) : NULL);

    emu_audio_reset();
    apply_video_config();
    update_savestates_data();
    rewind_reset();
    runahead_reset();
    set_debug_start_state();
    return true;
}

bool emu_power_off_adam(void)
{
    if (emu_is_busy() || gearcoleco->GetMachine() != GC_MACHINE_ADAM || !emu_flush_adam_media())
        return false;

    save_ram();
    events_release_adam_keys();

    gearcoleco->PowerOffAdam();

    emu_debug_command = Debug_Command_None;
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_step_frames_pending = 0;

    reset_buffers();
    emu_audio_reset();
    rewind_reset();
    runahead_reset();
    update_savestates_data();

    return true;
}

bool emu_unload_content(void)
{
    if ((loading_state.load() != Loading_State_None) || !emu_flush_adam_media())
        return false;

    save_ram();
    gearcoleco->UnloadContent();
    emu_adam_clear_host_media();

    loaded_content_path[0] = '\0';
    loaded_debug_identity[0] = '\0';

    reset_buffers();
    rewind_reset();
    runahead_reset();
    update_savestates_data();

    return true;
}


GC_Machine emu_get_machine(void)
{
    return loading_state.load() == Loading_State_None ? gearcoleco->GetMachine() : GC_MACHINE_AUTO;
}

const char* emu_get_content_path(void)
{
    return loaded_content_path;
}

const char* emu_get_content_name(void)
{
    if (loaded_content_path[0] != '\0')
        return get_filename(loaded_content_path);
    return gearcoleco->GetMachine() == GC_MACHINE_ADAM ? "ADAM" : "";
}

bool emu_get_debug_identity(char* identity, size_t identity_size)
{
    if (!IsValidPointer(identity) || (identity_size == 0))
        return false;

    identity[0] = '\0';

    if ((loading_state.load() != Loading_State_None) || emu_is_empty() || (loaded_debug_identity[0] == '\0'))
        return false;

    strncpy_fit(identity, loaded_debug_identity, identity_size);

    return true;
}

static void set_debug_identity(GC_Machine machine, const char* content_name)
{
    const char* machine_name = machine == GC_MACHINE_ADAM ? "ADAM" : "ColecoVision";

    if (!IsValidPointer(content_name) || (content_name[0] == '\0'))
    {
        strncpy_fit(loaded_debug_identity, machine_name, sizeof(loaded_debug_identity));
        return;
    }

    char name[1024];
    get_filename_without_extension(content_name, name, sizeof(name));
    snprintf(loaded_debug_identity, sizeof(loaded_debug_identity), "%s - %s", machine_name, name);
}

void emu_reset_rewind_timing(void)
{
    reset_rewind_timing();
}

void emu_update(void)
{
    if (loading_state.load() != Loading_State_None)
        return;

    emu_mcp_pump_commands();

    if (loading_state.load() != Loading_State_None)
        return;

    if (emu_is_empty())
    {
        gearcoleco->GetKeyMapper()->Close();
        update_key_map();
        return;
    }

    update_key_map();

    if (gearcoleco->GetKeyMapper()->IsOpen())
    {
        int mapper_samples = 0;
        gearcoleco->RunToVBlank(emu_frame_buffer, audio_buffer, &mapper_samples);
        emu_video_recording_frame_pending = false;
        memset(audio_buffer, 0, GC_AUDIO_QUEUE_SIZE * sizeof(s16));
        sound_queue_write(audio_buffer, GC_AUDIO_QUEUE_SIZE, false);
        return;
    }

    int sampleCount = 0;
    bool frame_executed = false;
    bool frame_completed = false;

    if (rewind_is_active())
    {
        int to_pop = get_rewind_pop_budget();

        for (int i = 0; i < to_pop; i++)
        {
            if (!rewind_pop())
                break;
            emu_video_frame_counter++;
        }

        int silence_count = GC_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
        return;
    }

    reset_rewind_timing();

    if (config_debug.debug)
    {
        bool breakpoint_hit = false;
        GearcolecoCore::GC_Debug_Run debug_run;
        debug_run.step_debugger = (emu_debug_command == Debug_Command_Step);
        debug_run.stop_on_breakpoint = !emu_debug_disable_breakpoints && (emu_debug_halt_step_frames_pending == 0);
        debug_run.stop_on_run_to_breakpoint = true;
        debug_run.stop_on_irq = emu_debug_irq_breakpoints && (emu_debug_halt_step_frames_pending == 0);

        bool executed = (emu_debug_command != Debug_Command_None) && !gearcoleco->IsPaused();

        if (executed)
        {
            Debug_Command debug_command = emu_debug_command;

            if (debug_command == Debug_Command_Step)
                gearcoleco->GetProcessor()->ClearRunToBreakpoint();

            rewind_commit_seek();
            breakpoint_hit = gearcoleco->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount, &debug_run);
            frame_executed = true;

            if (!breakpoint_hit && (debug_command == Debug_Command_StepFrame || debug_command == Debug_Command_Continue))
                frame_completed = true;
        }

        if (executed && (breakpoint_hit || emu_debug_command == Debug_Command_StepFrame || emu_debug_command == Debug_Command_Step))
        {
            emu_debug_pc_changed = true;

            if (config_debug.dis_look_ahead_count > 0)
                gearcoleco->GetProcessor()->DisassembleAhead(config_debug.dis_look_ahead_count);
        }

        if (executed && emu_debug_halt_step_frames_pending > 0)
        {
            if (breakpoint_hit)
                emu_debug_halt_step_frames_pending = 0;
            else if (emu_debug_command == Debug_Command_Continue)
            {
                emu_debug_halt_step_frames_pending--;

                if (emu_debug_halt_step_frames_pending == 0)
                {
                    emu_debug_command = Debug_Command_None;
                    emu_debug_pc_changed = true;

                    if (config_debug.dis_look_ahead_count > 0)
                        gearcoleco->GetProcessor()->DisassembleAhead(config_debug.dis_look_ahead_count);
                }
            }
        }

        if (breakpoint_hit)
        {
            emu_debug_command = Debug_Command_None;
            emu_debug_step_frames_pending = 0;
        }

        if (executed && emu_debug_command == Debug_Command_StepFrame && emu_debug_step_frames_pending > 0)
        {
            emu_debug_step_frames_pending--;
            if (emu_debug_step_frames_pending > 0)
                emu_debug_command = Debug_Command_StepFrame;
            else
                emu_debug_command = Debug_Command_None;
        }
        else if (executed && emu_debug_command != Debug_Command_Continue)
            emu_debug_command = Debug_Command_None;

        if (executed && emu_debug_command == Debug_Command_None)
            gearcoleco->GetProcessor()->ClearRunToBreakpoint();

        update_debug();
    }
    else
    {
        if (!gearcoleco->IsPaused())
        {
            rewind_commit_seek();

            int runahead = runahead_get_frames();
            if (runahead > 0)
                runahead_run(runahead, emu_frame_buffer, audio_buffer, &sampleCount);
            else
                gearcoleco->RunToVBlank(emu_frame_buffer, audio_buffer, &sampleCount);

            frame_executed = true;
            frame_completed = true;
        }
    }

    if (frame_executed)
    {
        if (frame_completed)
        {
            emu_frame_counter++;
            emu_video_frame_counter++;
            emu_adam_update();
        }
        rewind_push();

        if (emu_mcp_is_running())
            mcp_manager->GetAudio().Push(audio_buffer, sampleCount, emu_frame_counter, frame_completed);

        if (video_recorder_is_recording())
        {
            video_recorder_add_audio(audio_buffer, sampleCount);
            if (frame_completed)
            {
                if (video_recording_output)
                    emu_video_recording_frame_pending = true;
                else
                {
                    GC_RuntimeInfo runtime;
                    emu_get_runtime(runtime);
                    video_recorder_add_video(emu_frame_buffer, runtime.screen_width, runtime.screen_height, 4);
                }
            }
        }
    }

    if ((sampleCount > 0) && !gearcoleco->IsPaused())
    {
        sound_queue_write(audio_buffer, sampleCount, emu_audio_sync, emu_audio_rate_control, emu_audio_ratio, !emu_audio_sync);
    }
    else if (gearcoleco->IsPaused())
    {
        int silence_count = GC_AUDIO_QUEUE_SIZE;
        memset(audio_buffer, 0, silence_count * sizeof(s16));
        sound_queue_write(audio_buffer, silence_count, false);
    }
}

static void reset_rewind_timing(void)
{
    rewind_last_counter = 0;
    rewind_pop_accumulator = 0.0;
}

static int get_rewind_pop_budget(void)
{
    Uint64 now = SDL_GetPerformanceCounter();

    if (rewind_last_counter == 0)
    {
        rewind_last_counter = now;
        return 0;
    }

    double elapsed = (double)(now - rewind_last_counter) / (double)SDL_GetPerformanceFrequency();
    rewind_last_counter = now;

    if (elapsed < 0.0)
        elapsed = 0.0;
    else if (elapsed > 0.25)
        elapsed = 0.25;

    int frames_per_snapshot = rewind_get_frames_per_snapshot();
    if (frames_per_snapshot < 1)
        frames_per_snapshot = 1;

    double snapshots_per_second = (60.0 * (double)config_rewind.speed) / (double)frames_per_snapshot;
    rewind_pop_accumulator += elapsed * snapshots_per_second;

    int to_pop = (int)rewind_pop_accumulator;
    if (to_pop > 0)
        rewind_pop_accumulator -= (double)to_pop;

    return to_pop;
}

void emu_key_pressed(GC_Controllers controller, GC_Keys key)
{
    gearcoleco->KeyPressed(controller, key);
}

void emu_key_released(GC_Controllers controller, GC_Keys key)
{
    gearcoleco->KeyReleased(controller, key);
}

void emu_host_hotkey_used(void)
{
    if (IsValidPointer(gearcoleco))
        gearcoleco->DiscardDeferredHostKeys();
}

bool emu_has_pointer(void)
{
    return !emu_is_empty() && (config_emulator.spinner > 0);
}

bool emu_key_mapper_is_open(void)
{
    return IsValidPointer(gearcoleco) && gearcoleco->GetKeyMapper()->IsOpen();
}

void emu_key_mapper_toggle(void)
{
    if (emu_is_busy())
        return;

    KeyMapper* mapper = gearcoleco->GetKeyMapper();

    if (mapper->IsOpen())
    {
        mapper->Close();
        save_key_map();
        return;
    }

    if (emu_is_empty() || (gearcoleco->GetMachine() != GC_MACHINE_ADAM))
        return;

    update_key_map();
    mapper->SetHotkeyNames(config_hotkeys[config_HotkeyIndex_KeyboardMapper].str,
        config_hotkeys[config_HotkeyIndex_KeyMapping].str);
    mapper->Open();
}

void emu_key_mapper_set_pointer(int x, int y)
{
    if (!emu_is_busy())
        gearcoleco->GetKeyMapper()->SetPointer(x, y);
}

void emu_key_mapper_set_buttons(u8 buttons)
{
    if (emu_is_busy())
        return;

    KeyMapper* mapper = gearcoleco->GetKeyMapper();
    mapper->SetPointerButtons(buttons);

    if (!mapper->IsOpen())
        save_key_map();
}

bool emu_key_mapping_is_enabled(void)
{
    return !IsValidPointer(gearcoleco) || gearcoleco->GetKeyMap()->IsEnabled();
}

void emu_key_mapping_toggle(void)
{
    if (!emu_is_busy())
        gearcoleco->GetKeyMap()->SetEnabled(!gearcoleco->GetKeyMap()->IsEnabled());
}

const char* emu_key_map_get_path(void)
{
    return key_map_path.c_str();
}

const char* emu_key_map_get_global_path(void)
{
    return global_key_map_path.c_str();
}

void emu_key_map_save(void)
{
    if (!emu_is_busy())
        save_key_map();
}

void emu_spinner1(int movement)
{
    gearcoleco->Spinner1(movement);
}

void emu_spinner2(int movement)
{
    gearcoleco->Spinner2(movement);
}

void emu_pause(void)
{
    gearcoleco->Pause(true);
}

void emu_resume(void)
{
    gearcoleco->Pause(false);
}

bool emu_is_paused(void)
{
    return gearcoleco->IsPaused();
}

bool emu_is_debug_idle(void)
{
    return config_debug.debug && (emu_debug_command == Debug_Command_None);
}

bool emu_is_empty(void)
{
    if (loading_state.load() != Loading_State_None)
        return true;
    return !gearcoleco->IsReady();
}

bool emu_is_bios_loaded(void)
{
    return gearcoleco->GetMemory()->IsBiosLoaded();
}

void emu_save_persistent_data(void)
{
    save_ram();
}

void emu_reset(Cartridge::ForceConfiguration config, bool adam_computer, bool save_persistent_data)
{
    gui_debug_trace_logger_reset("reset");
    set_debug_start_state();
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_step_frames_pending = 0;
    emu_debug_pc_changed = true;
    emu_frame_counter = 0;
    reset_buffers();
    reset_rewind_timing();
    emu_audio_reset();
    if (save_persistent_data)
        emu_save_persistent_data();
    gearcoleco->SetVideoChip((GC_VideoChip)config_video.video_chip);
    gearcoleco->SetAdamRegion(config.region);
    if (adam_computer && gearcoleco->GetMachine() == GC_MACHINE_ADAM)
        gearcoleco->ResetAdamComputer();
    else
        gearcoleco->ResetROM(&config);
    apply_video_config();
    load_ram();
    rewind_reset();
    runahead_reset();
}

void emu_audio_mute(bool mute)
{
    gearcoleco->GetAudio()->Mute(mute);
}

void emu_audio_set_master_volume(float volume)
{
    gearcoleco->GetAudio()->SetMasterVolume(volume);
}

void emu_audio_reset(void)
{
    if (sound_queue_is_open())
        sound_queue_flush();
    else
        emu_audio_restart();
}

void emu_audio_restart(void)
{
    if (!host_audio_enabled)
        return;

    sound_queue_stop();
    sound_queue_start(GC_AUDIO_SAMPLE_RATE, 2, GC_AUDIO_QUEUE_SIZE, config_audio.buffer_count);
}

bool emu_is_audio_open(void)
{
    return sound_queue_is_open();
}

void emu_palette(GC_Color* palette)
{
    gearcoleco->GetVideo()->SetCustomPalette(palette);
}

void emu_predefined_palette(int palette)
{
    gearcoleco->GetVideo()->SetPredefinedPalette(palette);
}

void emu_save_ram(const char* file_path)
{
    if (!emu_is_empty())
        gearcoleco->SaveRam(file_path, true);
}

void emu_load_ram(const char* file_path, Cartridge::ForceConfiguration config)
{
    if (!emu_is_empty())
    {
        reset_mcp_audio();

        gui_debug_trace_logger_reset("media_change");
        save_ram();
        gearcoleco->ResetROM(&config);
        gearcoleco->LoadRam(file_path, true);
        rewind_reset();
        runahead_reset();
    }
}

bool emu_save_state_slot(int index)
{
    if (!emu_is_empty())
    {
        if (gearcoleco->GetMachine() == GC_MACHINE_ADAM)
        {
            char state_path[4096];
            bool saved = emu_adam_get_state_path(index, state_path, sizeof(state_path)) &&
                gearcoleco->SaveState(state_path, -1, true);
            if (index > 0)
                update_savestates_data();
            return saved;
        }

        const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
        bool saved = gearcoleco->SaveState(dir, index, true);
        if (index > 0)
            update_savestates_data();
        return saved;
    }
    return false;
}

bool emu_load_state_slot(int index)
{
    if (emu_is_empty())
        return false;

    if (gearcoleco->GetMachine() == GC_MACHINE_ADAM)
    {
        char state_path[4096];
        if (!emu_adam_get_state_path(index, state_path, sizeof(state_path)))
            return false;

        GC_SaveState_Header header = {};
        if (index == 0 && !gearcoleco->GetSaveStateHeader(-1, state_path, &header))
            return false;

        return emu_load_state_file(state_path);
    }

    const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
    GC_SaveState_Header header = {};
    if (index == 0 && !gearcoleco->GetSaveStateHeader(index, dir, &header))
        return false;

    if (!gearcoleco->LoadState(dir, index))
        return false;

    if (index == 0 && emu_is_paused() && header.screenshot_size > 0)
    {
        GC_RuntimeInfo runtime;
        gearcoleco->GetRuntimeInfo(runtime);
        if (header.screenshot_width == runtime.screen_width && header.screenshot_height == runtime.screen_height &&
            header.screenshot_size == (u32)(runtime.screen_width * runtime.screen_height * 4))
        {
            GC_SaveState_Screenshot screenshot = {};
            screenshot.data = emu_frame_buffer;
            screenshot.size = header.screenshot_size;
            gearcoleco->GetSaveStateScreenshot(index, dir, &screenshot);
        }
    }

    emu_debug_state_restored();
    events_sync_input();
    rewind_reset();
    runahead_reset();
    return true;
}

bool emu_save_state_file(const char* file_path)
{
    if (emu_is_empty())
        return false;

    return gearcoleco->SaveState(file_path, -1, gearcoleco->GetMachine() == GC_MACHINE_ADAM);
}

bool emu_load_state_file(const char* file_path)
{
    if (emu_is_empty())
        return false;

    if (!gearcoleco->LoadState(file_path, -1))
        return false;

    emu_debug_state_restored();
    emu_reconcile_adam_media_after_state_load();
    emu_restore_adam_state_screenshot(file_path);
    events_sync_input();
    rewind_reset();
    runahead_reset();
    return true;
}

void emu_debug_state_restored(void)
{
    reset_mcp_audio();

    gearcoleco->GetProcessor()->ResetDebuggerExecutionState();
    emu_debug_command = Debug_Command_None;
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_pc_changed = true;
}

void emu_get_runtime(GC_RuntimeInfo& runtime)
{
    gearcoleco->GetRuntimeInfo(runtime);
}

double emu_get_frame_rate(void)
{
    if (!IsValidPointer(gearcoleco))
        return 60.0;

    GC_RuntimeInfo runtime;
    emu_get_runtime(runtime);

    return runtime.fps;
}

void emu_get_info(char* info, int buffer_size)
{
    if (!emu_is_empty())
    {
        if (gearcoleco->GetMachine() == GC_MACHINE_ADAM)
        {
            int inserted = 0;
            int dirty = 0;
            for (int i = 0; i < GC_ADAM_MEDIA_SLOT_COUNT; i++)
            {
                AdamMedia* media = gearcoleco->GetAdamMedia((GC_AdamMediaSlot)i);
                if (IsValidPointer(media) && media->IsInserted())
                {
                    inserted++;
                    if (media->IsDirty())
                        dirty++;
                }
            }

            GC_RuntimeInfo runtime;
            gearcoleco->GetRuntimeInfo(runtime);
            snprintf(info, buffer_size,
                "Machine: ADAM\nBoot Mode: %s\nContent: %s\nMounted Media: %d\nDirty Media: %d\nScreen Resolution: %dx%d",
                gearcoleco->GetAdamBootMode() == GC_ADAM_BOOT_CARTRIDGE ? "Cartridge" : "Computer",
                emu_get_content_name(), inserted, dirty, runtime.screen_width, runtime.screen_height);
            return;
        }

        Cartridge* cart = gearcoleco->GetCartridge();
        GC_RuntimeInfo runtime;
        gearcoleco->GetRuntimeInfo(runtime);

        const char* filename = cart->GetFileName();
        const char* is_in_database = cart->IsInGameDatabase() ? "YES" : "NO";
        const char* pal = cart->IsPAL() ? "PAL" : "NTSC";
        const char* checksum = cart->IsValidROM() ? "VALID" : "FAILED";
        int rom_banks = cart->GetROMBankCount();
        const char* mapper = get_mapper(cart->GetType());

        snprintf(info, buffer_size, "File Name: %s\nInternal DB: %s\nMapper: %s\nRefresh Rate: %s\nCartridge Header: %s\nROM Banks: %d\nScreen Resolution: %dx%d", filename, is_in_database, mapper, pal, checksum, rom_banks, runtime.screen_width, runtime.screen_height);
    }
    else
    {
        snprintf(info, buffer_size, "There is no content loaded!");
    }
}

GearcolecoCore* emu_get_core(void)
{
    return gearcoleco;
}

void emu_debug_step_over(void)
{
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
    Processor* processor = emu_get_core()->GetProcessor();
    Processor::ProcessorState* proc_state = processor->GetState();
    Memory* memory = emu_get_core()->GetMemory();
    u16 pc = proc_state->PC->GetValue();
    GC_Disassembler_Record* record = memory->GetDisassemblerRecord(pc);

    if (IsValidPointer(record) && record->subroutine)
    {
        u16 return_address = pc + record->size;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
    {
        debug_step_instruction();
        return;
    }

    gearcoleco->Pause(false);
}

void emu_debug_step_into(void)
{
    debug_step_instruction();
}

void emu_debug_step_out(void)
{
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
    Processor* processor = emu_get_core()->GetProcessor();
    std::stack<Processor::GC_CallStackEntry>* call_stack = processor->GetDisassemblerCallStack();

    if (call_stack->size() > 0)
    {
        Processor::GC_CallStackEntry entry = call_stack->top();
        u16 return_address = entry.back;
        processor->AddRunToBreakpoint(return_address);
        emu_debug_command = Debug_Command_Continue;
    }
    else
    {
        debug_step_instruction();
        return;
    }

    gearcoleco->Pause(false);
}

void emu_debug_step_frame(void)
{
    emu_debug_step_frames(1);
}

void emu_debug_step_frames(int frames)
{
    if (frames < 1)
        frames = 1;

    gearcoleco->Pause(false);
    gearcoleco->GetProcessor()->ClearRunToBreakpoint();
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_step_frames_pending += frames;
    emu_debug_command = Debug_Command_StepFrame;
}

void emu_debug_break(void)
{
    gearcoleco->Pause(false);
    gearcoleco->GetProcessor()->ClearRunToBreakpoint();
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
    if (emu_debug_command == Debug_Command_Continue || emu_debug_command == Debug_Command_StepFrame)
    {
        emu_debug_command = Debug_Command_Step;
    }
}

void emu_debug_continue(void)
{
    gearcoleco->Pause(false);
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
    emu_debug_command = Debug_Command_Continue;
}

void emu_debug_enable(void)
{
    if (config_debug.debug)
        return;

    config_debug.debug = true;
    emu_debug_step_frames_pending = 0;
    emu_set_overscan(config_debug.overscan);

    if (emu_is_paused())
    {
        gearcoleco->Pause(false);
        emu_debug_command = Debug_Command_None;
    }
    else
        emu_debug_command = Debug_Command_Continue;
}

void emu_debug_override_start(bool paused)
{
    debug_start_override = true;
    debug_start_override_paused = paused;
}

void emu_debug_clear_start_override(void)
{
    debug_start_override = false;
}

bool emu_get_start_paused(void)
{
    return debug_start_override ? debug_start_override_paused : config_emulator.start_paused;
}

static void set_debug_start_state(void)
{
    bool paused = emu_get_start_paused();

    emu_debug_command = (config_debug.debug && !paused) ? Debug_Command_Continue : Debug_Command_None;
    emu_debug_step_frames_pending = 0;
    emu_debug_halt_step_frames_pending = 0;
}

void emu_set_disassembler_syntax(int syntax)
{
#if !defined(GEARCOLECO_DISABLE_DISASSEMBLER)
    if (IsValidPointer(gearcoleco))
        gearcoleco->GetProcessor()->SetDisassemblerSyntax((GC_Disassembler_Syntax)syntax);
#else
    UNUSED(syntax);
#endif
}

void emu_mcp_start(void)
{
    mcp_manager->Start();
}

void emu_mcp_stop(void)
{
    mcp_manager->Stop();
}

void emu_mcp_set_transport(int mode, int port, const char* address)
{
    mcp_manager->SetTransportMode((McpTransportMode)mode, port, address);
}

bool emu_mcp_is_running(void)
{
    return mcp_manager && mcp_manager->IsRunning();
}

int emu_mcp_get_transport_mode(void)
{
    return mcp_manager ? mcp_manager->GetTransportMode() : -1;
}

const char* emu_mcp_get_http_address(void)
{
    return mcp_manager ? mcp_manager->GetTcpAddress() : "";
}

int emu_mcp_get_http_port(void)
{
    return mcp_manager ? mcp_manager->GetTcpPort() : 0;
}

void emu_mcp_pump_commands(void)
{
    mcp_manager->PumpCommands(gearcoleco);
}

bool emu_load_bios(const char* file_path)
{
    return emu_load_adam_firmware(GC_ADAM_FIRMWARE_OS7, file_path);
}

void emu_video_no_sprite_limit(bool enabled)
{
    gearcoleco->GetVideo()->SetNoSpriteLimit(enabled);
}

void emu_set_video_chip(int video_chip)
{
    gearcoleco->SetVideoChip((GC_VideoChip)video_chip);
}

void emu_set_overscan(int overscan)
{
    switch (overscan)
    {
        case 0:
            gearcoleco->GetVideo()->SetOverscan(Video::OverscanDisabled);
            break;
        case 1:
            gearcoleco->GetVideo()->SetOverscan(Video::OverscanTopBottom);
            break;
        case 2:
            gearcoleco->GetVideo()->SetOverscan(Video::OverscanFull284);
            break;
        case 3:
            gearcoleco->GetVideo()->SetOverscan(Video::OverscanFull320);
            break;
        default:
            gearcoleco->GetVideo()->SetOverscan(Video::OverscanDisabled);
    }
}

bool emu_save_screenshot(const char* file_path)
{
    if (!gearcoleco->IsReady())
        return false;

    GC_RuntimeInfo runtime;
    emu_get_runtime(runtime);

    if (!stbi_write_png(file_path, runtime.screen_width, runtime.screen_height, 4, emu_frame_buffer,
        runtime.screen_width * 4))
        return false;

    Log("Screenshot saved to %s", file_path);
    return true;
}

bool emu_save_sprite(const char* file_path, int index, bool checkerboard)
{
    if (!gearcoleco->IsReady())
        return false;

    Video* video = gearcoleco->GetVideo();
    int sprite_size;
    u8* buffer;
    if (video->IsF18AHardware())
    {
        update_debug_f18a_sprite_buffers();
        sprite_size = emu_debug_f18a_sprite_sizes[index];
        render_debug_sprite(debug_f18a_sprite_buffers[index], emu_debug_f18a_sprite_buffers[index]);
        buffer = emu_debug_f18a_sprite_buffers[index];
    }
    else
    {
        update_debug_sprite_buffers();
        sprite_size = IsSetBit(video->GetRegisters()[1], 1) ? 16 : 8;
        render_debug_sprite(debug_sprite_buffers[index], emu_debug_sprite_buffers[index]);
        buffer = emu_debug_sprite_buffers[index];
    }

    u8 checker_buffer[16 * 16 * 4];

    if (checkerboard)
    {
        draw_sprite_checkerboard(buffer, checker_buffer, 16, 16, EMU_DEBUG_CHECKER_SIZE(sprite_size));
        buffer = checker_buffer;
    }

    if (!stbi_write_png(file_path, sprite_size, sprite_size, 4, buffer, 16 * 4))
        return false;

    Log("Sprite saved to %s", file_path);
    return true;
}

bool emu_save_background(const char* file_path)
{
    if (!gearcoleco->IsReady())
        return false;

    Video* video = gearcoleco->GetVideo();
    bool saved = false;
    if (video->IsF18AHardware())
    {
        update_debug_f18a_nametable_buffer();
        video->Render32bit(debug_f18a_nametable_buffer, emu_debug_f18a_nametable_buffer,
            GC_PIXEL_RGBA8888, GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT);
        saved = stbi_write_png(file_path, video->GetScreenWidth(), video->GetScreenHeight(), 4,
            emu_debug_f18a_nametable_buffer, GC_VIDEO_MAX_WIDTH * 4) != 0;
    }
    else
    {
        update_debug_background_buffer();
        video->Render32bit(debug_background_buffer, emu_debug_background_buffer, GC_PIXEL_RGBA8888, 256 * 256);
        saved = stbi_write_png(file_path, 256, 192, 4, emu_debug_background_buffer, 256 * 4) != 0;
    }

    if (!saved)
        return false;

    Log("Background saved to %s", file_path);
    return true;
}

bool emu_save_tiles(const char* file_path)
{
    if (!gearcoleco->IsReady())
        return false;

    Video* video = gearcoleco->GetVideo();
    bool saved = false;
    if (video->IsF18AHardware())
    {
        update_debug_f18a_pattern_buffer();
        video->Render32bit(debug_f18a_pattern_buffer, emu_debug_f18a_pattern_buffer, GC_PIXEL_RGBA8888, 256 * 256);
        u8* regs = video->GetRegisters();
        int mode = ((regs[0] & 0x04) << 1) | ((regs[0] & 0x02) << 1) | ((regs[1] & 0x08) >> 2) | ((regs[1] & 0x10) >> 4);
        int height = mode == 4 ? 192 : 64;
        saved = stbi_write_png(file_path, 256, height, 4, emu_debug_f18a_pattern_buffer, 256 * 4) != 0;
    }
    else
    {
        update_debug_tile_buffer();
        video->Render32bit(debug_tile_buffer, emu_debug_tile_buffer, GC_PIXEL_RGBA8888, 256 * 256);
        saved = stbi_write_png(file_path, 256, 256, 4, emu_debug_tile_buffer, 256 * 4) != 0;
    }

    if (!saved)
        return false;

    Log("Pattern table saved to %s", file_path);
    return true;
}

int emu_get_screenshot_png(unsigned char** out_buffer)
{
    if (!gearcoleco->IsReady())
        return 0;

    GC_RuntimeInfo runtime;
    emu_get_runtime(runtime);

    int stride = runtime.screen_width * 4;
    int len = 0;

    *out_buffer = stbi_write_png_to_mem(emu_frame_buffer, stride,
                        runtime.screen_width, runtime.screen_height, 4, &len);

    return len;
}

int emu_get_sprite_png(int sprite_index, bool checkerboard, unsigned char** out_buffer)
{
    if (!gearcoleco->IsReady())
        return 0;

    if (sprite_index < 0 || sprite_index >= GC_MAX_SPRITES)
        return 0;

    Video* video = gearcoleco->GetVideo();
    int sprite_size;
    u8* buffer;
    if (video->IsF18AHardware())
    {
        update_debug_f18a_sprite_buffers();
        sprite_size = emu_debug_f18a_sprite_sizes[sprite_index];
        render_debug_sprite(debug_f18a_sprite_buffers[sprite_index], emu_debug_f18a_sprite_buffers[sprite_index]);
        buffer = emu_debug_f18a_sprite_buffers[sprite_index];
    }
    else
    {
        update_debug_sprite_buffers();
        sprite_size = IsSetBit(video->GetRegisters()[1], 1) ? 16 : 8;
        render_debug_sprite(debug_sprite_buffers[sprite_index], emu_debug_sprite_buffers[sprite_index]);
        buffer = emu_debug_sprite_buffers[sprite_index];
    }

    if (!buffer)
        return 0;

    u8 checker_buffer[16 * 16 * 4];

    if (checkerboard)
    {
        draw_sprite_checkerboard(buffer, checker_buffer, 16, 16, EMU_DEBUG_CHECKER_SIZE(sprite_size));
        buffer = checker_buffer;
    }

    int len = 0;
    *out_buffer = stbi_write_png_to_mem(buffer, 16 * 4, sprite_size, sprite_size, 4, &len);

    return len;
}

bool emu_start_vgm_recording(const char* file_path)
{
    if (!gearcoleco->IsReady())
        return false;

    if (gearcoleco->GetAudio()->IsVgmRecording())
        emu_stop_vgm_recording();

    GC_RuntimeInfo runtime;
    gearcoleco->GetRuntimeInfo(runtime);

    bool is_pal = (runtime.region == Region_PAL);
    int clock_rate = is_pal ? GC_MASTER_CLOCK_PAL : GC_MASTER_CLOCK_NTSC;
    VgmMetadata metadata;
    Cartridge* cartridge = gearcoleco->GetCartridge();
    metadata.game_name = gearcoleco->GetMachine() == GC_MACHINE_ADAM ? emu_get_content_name() :
        (cartridge->IsInGameDatabase() ? cartridge->GetGameDatabaseName() : cartridge->GetFileName());
    metadata.system_name = gearcoleco->GetMachine() == GC_MACHINE_ADAM ? "Coleco ADAM" : "ColecoVision";
    metadata.comment = "Created with " GEARCOLECO_TITLE " " GEARCOLECO_VERSION;

    if (!gearcoleco->GetAudio()->StartVgmRecording(file_path, clock_rate, is_pal, metadata))
        return false;

    Log("VGM recording started: %s", file_path);
    return true;
}

void emu_stop_vgm_recording(void)
{
    if (gearcoleco->GetAudio()->IsVgmRecording())
    {
        gearcoleco->GetAudio()->StopVgmRecording();
        Log("VGM recording stopped");
    }
}

bool emu_is_vgm_recording(void)
{
    return gearcoleco->GetAudio()->IsVgmRecording();
}

bool emu_start_video_recording(const char* file_path)
{
    if (!gearcoleco->IsReady())
        return false;

    if (video_recorder_is_recording() && !emu_stop_video_recording())
        return false;

    GC_RuntimeInfo runtime;
    emu_get_runtime(runtime);

    int width = 0;
    int height = 0;
    video_recording_output = ogl_renderer_get_output_size(&width, &height) && (width > 1) && (height > 1);
    emu_video_recording_frame_pending = false;

    if (video_recording_output)
    {
        width &= ~1;
        height &= ~1;
    }
    else
        get_video_recording_size(runtime, &width, &height);

    if (!video_recorder_start(file_path, width, height, emu_get_frame_rate(), GC_AUDIO_SAMPLE_RATE, (Video_Recorder_Quality)config_video.recording_quality))
        return false;

    Log("Video recording started: %s (%dx%d%s)", file_path, width, height, video_recording_output ? ", shader output" : "");
    return true;
}

bool emu_stop_video_recording(void)
{
    if (!video_recorder_is_recording())
        return false;

    ogl_renderer_flush_recording();
    if (!video_recorder_stop())
        return false;

    Log("Video recording stopped");
    return true;
}

bool emu_is_video_recording(void)
{
    return video_recorder_is_recording();
}

static void get_video_recording_size(const GC_RuntimeInfo& runtime, int* width, int* height)
{
    int selected_ratio = config_debug.debug ? 0 : config_video.ratio;
    float ratio = 0.0f;

    if (config_video.recording_ratio > 0)
        selected_ratio = config_video.recording_ratio - 1;

    switch (selected_ratio)
    {
        case 1:
            ratio = 4.0f / 3.0f;
            break;
        case 2:
            ratio = 16.0f / 9.0f;
            break;
        case 3:
            ratio = 16.0f / 10.0f;
            break;
        default:
            ratio = (float)runtime.screen_width / (float)runtime.screen_height;
    }

    *height = runtime.screen_height * config_video.recording_scale;
    *width = (int)roundf((float)*height * ratio);
    *width += *width & 1;
    *height += *height & 1;
}

static void save_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    gearcoleco->SaveRam(dir);
}

static void load_ram(void)
{
    const char* dir = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    gearcoleco->LoadRam(dir);
}

static void update_key_map(void)
{
    update_key_map_built_in();

    std::string title;
    std::string path = get_key_map_path(&title);
    std::string global_path = get_global_key_map_path();
    KeyMap* key_map = gearcoleco->GetKeyMap();

    gearcoleco->GetKeyMapper()->SetTitle(title.c_str());

    if ((path == key_map_path) && (global_path == global_key_map_path))
        return;

    save_key_map();

    if (global_path != global_key_map_path)
    {
        global_key_map_path = global_path;
        load_key_map_layer(GC_KEY_MAP_GLOBAL, global_path);
    }

    if (path == key_map_path)
        return;

    key_map_path = path;
    key_map->SetEnabled(true);
    load_key_map_layer(GC_KEY_MAP_USER, path);
}

static void load_key_map_layer(GC_KeyMapLayer layer, const std::string& path)
{
    KeyMap* key_map = gearcoleco->GetKeyMap();

    key_map->ClearLayer(layer);
    key_map->SetChanged(layer, false);

    if (path.empty())
        return;

    std::ifstream file;
    open_ifstream_utf8(file, path.c_str(), std::ios::in | std::ios::binary);

    if (!file.is_open())
        return;

    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::string error;

    if (!key_map->SetLayer(layer, text.c_str(), &error))
    {
        key_map->ClearLayer(layer);
        Log("Ignoring the key map %s: %s", path.c_str(), error.c_str());
        gui_notify(gui_NotificationError, ICON_MD_KEYBOARD, "Key map ignored", error.c_str(), "key_map");
    }
}

static void update_key_map_built_in(void)
{
    SDL_Scancode keys[config_adam_key_count];

    for (int i = 0; i < config_adam_key_count; i++)
    {
        SDL_Scancode key = config_emulator.adam_keys[i];
        keys[i] = ((key != SDL_SCANCODE_UNKNOWN) && !events_adam_reserved_key(key)) ? key : SDL_SCANCODE_UNKNOWN;
    }

    if (key_map_built_in_valid && (memcmp(keys, key_map_built_in_keys, sizeof(keys)) == 0))
        return;

    memcpy(key_map_built_in_keys, keys, sizeof(keys));
    key_map_built_in_valid = true;

    KeyMap* key_map = gearcoleco->GetKeyMap();
    key_map->ResetBuiltIn(false);

    for (int i = config_adam_key_count - 1; i >= 0; i--)
    {
        if ((keys[i] == SDL_SCANCODE_UNKNOWN) || (keys[i] >= GC_HOST_KEY_COUNT))
            continue;

        GC_KeyMapEntry entry;
        memset(&entry, 0, sizeof(entry));
        entry.set = true;
        entry.count = 1;
        entry.keys[0] = (u8)config_adam_keys[i].key;
        key_map->SetEntry(GC_KEY_MAP_BUILT_IN, (u16)keys[i], entry);
    }
}

static std::string get_key_map_path(std::string* title)
{
    *title = "";

    if (gearcoleco->GetMachine() != GC_MACHINE_ADAM)
        return "";

    const char* content = emu_get_content_path();

    if (content[0] == '\0')
        return "";

    const char* directory = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    char folder[4096];
    char name[1024];
    char path[4096];

    if (!IsValidPointer(directory))
    {
        get_directory(content, folder, sizeof(folder));
        directory = folder;
    }

    get_filename_without_extension(content, name, sizeof(name));
    join_path(directory, (std::string(name) + ".keys").c_str(), path, sizeof(path));

    std::string global = get_global_key_map_path();

    if ((global.size() == strlen(path)) && ends_with_no_case(path, global.c_str()))
        return "";

    *title = get_filename(content);
    return path;
}

static std::string get_global_key_map_path(void)
{
    const char* directory = get_configurated_dir(config_emulator.savefiles_dir_option, config_emulator.savefiles_path.c_str());
    char path[4096];

    join_path(IsValidPointer(directory) ? directory : config_root_path, "ADAM.keys", path, sizeof(path));
    return path;
}

static void save_key_map_layer(GC_KeyMapLayer layer, const std::string& path)
{
    KeyMap* key_map = gearcoleco->GetKeyMap();

    if (!key_map->IsChanged(layer) || path.empty())
        return;

    if (key_map->IsLayerEmpty(layer))
    {
        remove_file_utf8(path.c_str());
        key_map->SetChanged(layer, false);
        return;
    }

    std::string text = "[keys]\n" + key_map->GetLayer(layer);
    std::ofstream file;
    open_ofstream_utf8(file, path.c_str(), std::ios::out | std::ios::binary | std::ios::trunc);

    if (file.is_open())
        file.write(text.c_str(), (std::streamsize)text.size());

    if (file.is_open() && !file.fail())
        key_map->SetChanged(layer, false);
    else
    {
        Log("Unable to save the key map %s", path.c_str());
        gui_notify(gui_NotificationError, ICON_MD_KEYBOARD, "Unable to save the key map", path.c_str(), "key_map");
    }
}

static void save_key_map(void)
{
    save_key_map_layer(GC_KEY_MAP_USER, key_map_path);
    save_key_map_layer(GC_KEY_MAP_GLOBAL, global_key_map_path);
}

static void reset_mcp_audio(void)
{
    if (emu_mcp_is_running())
        mcp_manager->GetAudio().Reset();
}

static void reset_buffers(void)
{
    reset_mcp_audio();

    for (int i = 0; i < EMU_FRAME_BUFFER_SIZE; i++)
        emu_frame_buffer[i] = 0;

    for (int i = 0; i < GC_AUDIO_BUFFER_SIZE; i++)
        audio_buffer[i] = 0;
}

static const char* get_mapper(Cartridge::CartridgeTypes type)
{
    switch (type)
    {
    case Cartridge::CartridgeColecoVision:
        return "ColecoVision";
    case Cartridge::CartridgeMegaCart:
        return "MegaCart";
    case Cartridge::CartridgeActivisionCart:
        return "Activision";
    case Cartridge::CartridgeOCM:
        return "OCM";
    case Cartridge::CartridgePhoenixSGM:
        return "Phoenix SGM";
    case Cartridge::CartridgeNotSupported:
        return "Not Supported";
    default:
        return "Undefined";
    }
}

static const char* get_configurated_dir(int location, const char* path)
{
    switch ((Directory_Location)location)
    {
        default:
        case Directory_Location_Default:
            return config_root_path;
        case Directory_Location_ROM:
            return NULL;
        case Directory_Location_Custom:
            return path;
    }
}


static void init_debug(void)
{
    emu_debug_background_buffer = new u8[256 * 256 * 4];
    emu_debug_tile_buffer = new u8[32 * 32 * 64 * 4];
    emu_debug_f18a_nametable_buffer = new u8[GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT * 4];
    emu_debug_f18a_pattern_buffer = new u8[256 * 256 * 4];
    debug_background_buffer = new u16[256 * 256];
    debug_tile_buffer = new u16[32 * 32 * 64];
    debug_f18a_nametable_buffer = new u16[GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT];
    debug_f18a_pattern_buffer = new u16[256 * 256];

    memset(debug_tile_buffer, 0, 32 * 32 * 64 * sizeof(u16));
    memset(emu_debug_tile_buffer, 0, 32 * 32 * 64 * 4);
    memset(debug_f18a_nametable_buffer, 0, GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT * sizeof(u16));
    memset(emu_debug_f18a_nametable_buffer, 0, GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT * 4);
    memset(debug_f18a_pattern_buffer, 0, 256 * 256 * sizeof(u16));
    memset(emu_debug_f18a_pattern_buffer, 0, 256 * 256 * 4);

    for (int s = 0; s < GC_MAX_SPRITES; s++)
    {
        emu_debug_sprite_buffers[s] = new u8[16 * 16 * 4];
        debug_sprite_buffers[s] = new u16[16 * 16];
        emu_debug_f18a_sprite_buffers[s] = new u8[16 * 16 * 4];
        debug_f18a_sprite_buffers[s] = new u16[16 * 16];
        emu_debug_f18a_sprite_sizes[s] = 8;
        memset(debug_sprite_buffers[s], 0, 16 * 16 * sizeof(u16));
        memset(emu_debug_sprite_buffers[s], 0, 16 * 16 * 4);
        memset(debug_f18a_sprite_buffers[s], 0, 16 * 16 * sizeof(u16));
        memset(emu_debug_f18a_sprite_buffers[s], 0, 16 * 16 * 4);
    }

    memset(debug_background_buffer, 0, 256 * 256 * sizeof(u16));
    memset(emu_debug_background_buffer, 0, 256 * 256 * 4);
}

static void destroy_debug(void)
{
    SafeDeleteArray(emu_debug_background_buffer);
    SafeDeleteArray(emu_debug_tile_buffer);
    SafeDeleteArray(debug_background_buffer);
    SafeDeleteArray(debug_tile_buffer);
    SafeDeleteArray(emu_debug_f18a_nametable_buffer);
    SafeDeleteArray(emu_debug_f18a_pattern_buffer);
    SafeDeleteArray(debug_f18a_nametable_buffer);
    SafeDeleteArray(debug_f18a_pattern_buffer);

    for (int s = 0; s < GC_MAX_SPRITES; s++)
    {
        SafeDeleteArray(emu_debug_sprite_buffers[s]);
        SafeDeleteArray(debug_sprite_buffers[s]);
        SafeDeleteArray(emu_debug_f18a_sprite_buffers[s]);
        SafeDeleteArray(debug_f18a_sprite_buffers[s]);
    }
}

static void debug_step_instruction(void)
{
    emu_debug_step_frames_pending = 0;
    Processor* processor = emu_get_core()->GetProcessor();
    u16 pc = processor->GetState()->PC->GetValue();

    emu_debug_halt_step_frames_pending = 0;

    if (processor->Halted() || (emu_get_core()->GetMemory()->DebugRetrieve(pc) == 0x76))
    {
        processor->AddRunToBreakpoint(pc + 1);
        emu_debug_halt_step_frames_pending = kDebugHaltStepMaxFrames;
        emu_debug_command = Debug_Command_Continue;
    }
    else
        emu_debug_command = Debug_Command_Step;

    gearcoleco->Pause(false);
}

static void update_debug(void)
{
    Video* video = gearcoleco->GetVideo();

    if (video->IsF18AHardware())
    {
        if (config_debug.show_f18a_nametables)
        {
            update_debug_f18a_nametable_buffer();
            video->Render32bit(debug_f18a_nametable_buffer, emu_debug_f18a_nametable_buffer,
                GC_PIXEL_RGBA8888, GC_VIDEO_MAX_WIDTH * GC_VIDEO_MAX_HEIGHT);
        }
        if (config_debug.show_f18a_patterns)
        {
            update_debug_f18a_pattern_buffer();
            video->Render32bit(debug_f18a_pattern_buffer, emu_debug_f18a_pattern_buffer,
                GC_PIXEL_RGBA8888, 256 * 256);
        }
        if (config_debug.show_f18a_sprites)
        {
            update_debug_f18a_sprite_buffers();
            for (int s = 0; s < GC_MAX_SPRITES; s++)
                render_debug_sprite(debug_f18a_sprite_buffers[s], emu_debug_f18a_sprite_buffers[s]);
        }
    }
    else
    {
        if (config_debug.show_tms9918a_nametable)
        {
            update_debug_background_buffer();
            video->Render32bit(debug_background_buffer, emu_debug_background_buffer,
                GC_PIXEL_RGBA8888, 256 * 256);
        }
        if (config_debug.show_tms9918a_patterns)
        {
            update_debug_tile_buffer();
            video->Render32bit(debug_tile_buffer, emu_debug_tile_buffer,
                GC_PIXEL_RGBA8888, 32 * 32 * 64);
        }
        if (config_debug.show_tms9918a_sprites)
        {
            update_debug_sprite_buffers();
            for (int s = 0; s < GC_MAX_SPRITES; s++)
                render_debug_sprite(debug_sprite_buffers[s], emu_debug_sprite_buffers[s]);
        }
    }
}

static void update_debug_background_buffer(void)
{
    Video* video = gearcoleco->GetVideo();
    u8* vram = video->GetVRAM();
    u8* regs = video->GetRegisters();
    int mode = video->GetMode();

    int name_table_addr = regs[2] << 10;
    int color_table_addr = regs[3] << 6;
    int pattern_table_addr = regs[4] << 11;
    int region_mask = ((regs[4] & 0x03) << 8) | 0xFF;
    int color_mask = ((regs[3] & 0x7F) << 3) | 0x07;
    int backdrop_color = regs[7] & 0x0F;
    backdrop_color = (backdrop_color > 0) ? backdrop_color : 1;
    int region = 0;

    switch (mode)
    {
        case 1:
        case 3:
        {
            if (mode == 3)
                pattern_table_addr &= 0x2000;

            int fg_color = (regs[7] >> 4) & 0x0F;
            int bg_color = backdrop_color;
            fg_color = (fg_color > 0) ? fg_color : backdrop_color;

            for (int line = 0; line < 192; line++)
            {
                int line_offset = line * GC_RESOLUTION_WIDTH;
                int tile_y = line >> 3;
                int tile_y_offset = line & 7;
                int line_region = (tile_y & 0x18) << 5;

                for (int tile_x = 0; tile_x < 40; tile_x++)
                {
                    int tile_number = (tile_y * 40) + tile_x;
                    int name_tile_addr = name_table_addr + tile_number;
                    int name_tile = vram[name_tile_addr & 0x3FFF];

                    if (mode == 3)
                        name_tile = (name_tile + line_region) & region_mask;

                    u8 pattern_line = vram[(pattern_table_addr + (name_tile << 3) + tile_y_offset) & 0x3FFF];

                    int screen_offset = line_offset + (tile_x * 6);

                    for (int tile_pixel = 0; tile_pixel < 6; tile_pixel++)
                    {
                        int pixel = screen_offset + tile_pixel;
                        if (pixel < 256 * 256)
                            debug_background_buffer[pixel] = IsSetBit(pattern_line, 7 - tile_pixel) ? fg_color : bg_color;
                    }
                }
            }
            return;
        }
        case 2:
        {
            pattern_table_addr &= 0x2000;
            color_table_addr &= 0x2000;
            break;
        }
        case 4:
        {
            break;
        }
        case 5:
        case 7:
        {
            int fg_color = (regs[7] >> 4) & 0x0F;
            int bg_color = backdrop_color;
            fg_color = (fg_color > 0) ? fg_color : backdrop_color;

            for (int line = 0; line < 192; line++)
            {
                int line_offset = line * GC_RESOLUTION_WIDTH;

                for (int x = 0; x < GC_RESOLUTION_WIDTH; x++)
                    debug_background_buffer[line_offset + x] = bg_color;

                for (int tile_x = 0; tile_x < 40; tile_x++)
                {
                    int screen_offset = line_offset + (tile_x * 6);

                    for (int tile_pixel = 0; tile_pixel < 4; tile_pixel++)
                        debug_background_buffer[screen_offset + tile_pixel] = fg_color;
                }
            }
            return;
        }
        case 6:
        {
            pattern_table_addr &= 0x2000;
            break;
        }
    }

    for (int line = 0; line < 192; line++)
    {
        int line_offset = line * GC_RESOLUTION_WIDTH;
        int tile_y = line >> 3;
        int tile_y_offset = line & 7;
        region = (tile_y & 0x18) << 5;

        for (int tile_x = 0; tile_x < 32; tile_x++)
        {
            int tile_number = (tile_y << 5) + tile_x;
            int name_tile_addr = name_table_addr + tile_number;
            int name_tile = vram[name_tile_addr & 0x3FFF];
            u8 pattern_line = 0;
            u8 color_line = 0;

            if ((mode == 4) || (mode == 6))
            {
                if (mode == 6)
                    name_tile = (name_tile + region) & region_mask;

                int offset_color = pattern_table_addr + (name_tile << 3) + ((line >> 2) & 0x07);
                color_line = vram[offset_color & 0x3FFF];

                int left_color = color_line >> 4;
                int right_color = color_line & 0x0F;
                left_color = (left_color > 0) ? left_color : backdrop_color;
                right_color = (right_color > 0) ? right_color : backdrop_color;

                int screen_offset = line_offset + (tile_x << 3);

                for (int tile_pixel = 0; tile_pixel < 4; tile_pixel++)
                {
                    int pixel = screen_offset + tile_pixel;
                    if (pixel < 256 * 256)
                        debug_background_buffer[pixel] = left_color;
                }

                for (int tile_pixel = 4; tile_pixel < 8; tile_pixel++)
                {
                    int pixel = screen_offset + tile_pixel;
                    if (pixel < 256 * 256)
                        debug_background_buffer[pixel] = right_color;
                }

                continue;
            }
            else if (mode == 0)
            {
                pattern_line = vram[(pattern_table_addr + (name_tile << 3) + tile_y_offset) & 0x3FFF];
                color_line = vram[(color_table_addr + (name_tile >> 3)) & 0x3FFF];
            }
            else if (mode == 2)
            {
                name_tile += region;
                pattern_line = vram[(pattern_table_addr + ((name_tile & region_mask) << 3) + tile_y_offset) & 0x3FFF];
                color_line = vram[(color_table_addr + ((name_tile & color_mask) << 3) + tile_y_offset) & 0x3FFF];
            }

            int fg_color = color_line >> 4;
            int bg_color = color_line & 0x0F;
            fg_color = (fg_color > 0) ? fg_color : backdrop_color;
            bg_color = (bg_color > 0) ? bg_color : backdrop_color;

            int screen_offset = line_offset + (tile_x << 3);

            for (int tile_pixel = 0; tile_pixel < 8; tile_pixel++)
            {
                int pixel = screen_offset + tile_pixel;
                if (pixel < 256 * 256)
                    debug_background_buffer[pixel] = IsSetBit(pattern_line, 7 - tile_pixel) ? fg_color : bg_color;
            }
        }
    }
}

int emu_get_tms9918a_pattern_table_address(int section)
{
    Video* video = gearcoleco->GetVideo();
    u8* regs = video->GetRegisters();
    int mode = video->GetMode();
    bool split_pattern_table = (mode == 2) || (mode == 3) || (mode == 6);

    if (split_pattern_table && (section == 3))
        return (regs[6] & 0x07) << 11;

    int base = (regs[4] & (split_pattern_table ? 0x04 : 0x07)) << 11;
    return (base + section * 0x800) & 0x3FFF;
}

static void update_debug_tile_buffer(void)
{
    Video* video = gearcoleco->GetVideo();
    u8* vram = video->GetVRAM();
    u8* regs = video->GetRegisters();
    int mode = video->GetMode();

    bool split_pattern_table = (mode == 2) || (mode == 3) || (mode == 6);
    int pattern_table_addr = emu_get_tms9918a_pattern_table_address(0);
    int height = split_pattern_table ? 192 : 256;

    if (emu_debug_tile_color_mode)
    {
        int color_table_addr = regs[3] << 6;
        int backdrop_color = regs[7] & 0x0F;
        backdrop_color = (backdrop_color > 0) ? backdrop_color : 1;

        if (mode == 2)
            color_table_addr &= 0x2000;

        for (int y = 0; y < height; y++)
        {
            int width_y = (y * 256);
            int tile_y = y / 8;
            int offset_y = y & 0x7;

            for (int x = 0; x < 256; x++)
            {
                int tile_x = x / 8;
                int offset_x = 7 - (x & 0x7);
                int pixel = width_y + x;

                int tile_number = (tile_y * 32) + tile_x;
                u8 pattern_line = 0;
                u8 color_line = 0;
                int fg_color = 15;
                int bg_color = 0;

                if ((mode == 1) || (mode == 3))
                {
                    fg_color = (regs[7] >> 4) & 0x0F;
                    bg_color = backdrop_color;
                    fg_color = (fg_color > 0) ? fg_color : backdrop_color;

                    int tile_data_addr = (pattern_table_addr + (tile_number * 8) + offset_y) & 0x3FFF;
                    pattern_line = vram[tile_data_addr];
                }
                else if ((mode == 4) || (mode == 6))
                {
                    int offset_color = pattern_table_addr + (tile_number << 3) + ((tile_y & 0x03) << 1) + (offset_y & 0x04 ? 1 : 0);
                    color_line = vram[offset_color & 0x3FFF];

                    int left_color = color_line >> 4;
                    int right_color = color_line & 0x0F;
                    left_color = (left_color > 0) ? left_color : backdrop_color;
                    right_color = (right_color > 0) ? right_color : backdrop_color;

                    if ((x & 0x07) < 4)
                        debug_tile_buffer[pixel] = left_color;
                    else
                        debug_tile_buffer[pixel] = right_color;
                    continue;
                }
                else if (mode == 0)
                {
                    int tile_data_addr = (pattern_table_addr + (tile_number * 8) + offset_y) & 0x3FFF;
                    pattern_line = vram[tile_data_addr];
                    color_line = vram[(color_table_addr + (tile_number >> 3)) & 0x3FFF];

                    fg_color = color_line >> 4;
                    bg_color = color_line & 0x0F;
                    fg_color = (fg_color > 0) ? fg_color : backdrop_color;
                    bg_color = (bg_color > 0) ? bg_color : backdrop_color;
                }
                else if (mode == 2)
                {
                    int tile_data_addr = (pattern_table_addr + (tile_number * 8) + offset_y) & 0x3FFF;
                    pattern_line = vram[tile_data_addr];
                    color_line = vram[(color_table_addr + (tile_number * 8) + offset_y) & 0x3FFF];

                    fg_color = color_line >> 4;
                    bg_color = color_line & 0x0F;
                    fg_color = (fg_color > 0) ? fg_color : backdrop_color;
                    bg_color = (bg_color > 0) ? bg_color : backdrop_color;
                }
                else
                {
                    int tile_data_addr = (pattern_table_addr + (tile_number * 8) + offset_y) & 0x3FFF;
                    pattern_line = vram[tile_data_addr];
                    fg_color = 15;
                    bg_color = 0;
                }

                bool color_bit = IsSetBit(pattern_line, offset_x);
                debug_tile_buffer[pixel] = color_bit ? fg_color : bg_color;
            }
        }
    }
    else
    {
        for (int y = 0; y < height; y++)
        {
            int width_y = (y * 256);
            int tile_y = y / 8;
            int offset_y = y & 0x7;

            for (int x = 0; x < 256; x++)
            {
                int tile_x = x / 8;
                int offset_x = 7 - (x & 0x7);
                int pixel = width_y + x;

                int tile_number = (tile_y * 32) + tile_x;

                int tile_data_addr = (pattern_table_addr + (tile_number * 8) + offset_y) & 0x3FFF;
                bool color = IsSetBit(vram[tile_data_addr], offset_x);

                debug_tile_buffer[pixel] = color ? 15 : 0;
            }
        }
    }

    if (!split_pattern_table)
        return;

    int sprite_pattern_addr = emu_get_tms9918a_pattern_table_address(3);
    for (int tile = 0; tile < 256; tile++)
    {
        int x = (tile % 32) * 8;
        int y = (tile / 32) * 8;
        if (emu_debug_sprite_patterns_16)
        {
            x = ((tile / 4) % 16) * 16 + ((tile >> 1) & 1) * 8;
            y = (tile / 64) * 16 + (tile & 1) * 8;
        }

        for (int line = 0; line < 8; line++)
        {
            u8 pattern = vram[sprite_pattern_addr + tile * 8 + line];
            int pixel = (height + y + line) * 256 + x;
            for (int bit = 0; bit < 8; bit++)
                debug_tile_buffer[pixel + bit] = IsSetBit(pattern, 7 - bit) ? 15 : 0;
        }
    }
}

static void update_debug_sprite_buffers(void)
{
    Video* video = gearcoleco->GetVideo();
    u8* regs = video->GetRegisters();
    u8* vram = video->GetVRAM();

    int sprite_size = IsSetBit(regs[1], 1) ? 16 : 8;
    u16 sprite_attribute_addr = (regs[5] & 0x7F) << 7;
    u16 sprite_pattern_addr = (regs[6] & 0x07) << 11;

    for (int s = 0; s < GC_MAX_SPRITES; s++)
    {
        int sprite_attribute_offset = sprite_attribute_addr + (s << 2);
        int sprite_color = vram[sprite_attribute_offset + 3] & 0x0F;
        int sprite_tile = vram[sprite_attribute_offset + 2];
        sprite_tile &= (sprite_size == 16) ? 0xFC : 0xFF;

        for (int pixel_y = 0; pixel_y < sprite_size; pixel_y++)
        {
            int sprite_line_addr = (sprite_pattern_addr + (sprite_tile << 3) + pixel_y) & 0x3FFF;

            for (int pixel_x = 0; pixel_x < 16; pixel_x++)
            {
                if ((sprite_size == 8) && (pixel_x == 8))
                    break;

                int pixel = (pixel_y * 16) + pixel_x;

                bool sprite_pixel = false;

                if (pixel_x < 8)
                    sprite_pixel = IsSetBit(vram[sprite_line_addr], 7 - pixel_x);
                else
                    sprite_pixel = IsSetBit(vram[(sprite_line_addr + 16) & 0x3FFF], 15 - pixel_x);

                debug_sprite_buffers[s][pixel] = sprite_pixel ? sprite_color : 0;
            }
        }
    }
}

static void update_debug_f18a_nametable_buffer(void)
{
    F18A* video = static_cast<F18A*>(gearcoleco->GetVideo());
    video->RenderDebugNameTable(debug_f18a_nametable_buffer, emu_debug_f18a_layer != 0);
}

static void update_debug_f18a_pattern_buffer(void)
{
    F18A* video = static_cast<F18A*>(gearcoleco->GetVideo());
    video->RenderDebugPatternTable(debug_f18a_pattern_buffer, emu_debug_f18a_pattern_palette);
}

static void update_debug_f18a_sprite_buffers(void)
{
    F18A* video = static_cast<F18A*>(gearcoleco->GetVideo());
    for (int s = 0; s < GC_MAX_SPRITES; s++)
    {
        emu_debug_f18a_sprite_sizes[s] = video->RenderDebugSprite(debug_f18a_sprite_buffers[s], s);
    }
}

static void render_debug_sprite(u16* source, u8* destination)
{
    gearcoleco->GetVideo()->Render32bit(source, destination, GC_PIXEL_RGBA8888, 16 * 16);

    for (int i = 0; i < (16 * 16); i++)
    {
        if (source[i] == 0)
            memset(destination + (i << 2), 0, 4);
    }
}

static void draw_sprite_checkerboard(const u8* source, u8* destination, int width, int height, int cell_size)
{
    for (int y = 0; y < height; y++)
    {
        for (int x = 0; x < width; x++)
        {
            int index = ((y * width) + x) << 2;

            if (source[index + 3] != 0)
            {
                memcpy(destination + index, source + index, 4);
                continue;
            }

            bool dark = (((x / cell_size) + (y / cell_size)) & 1) != 0;
            memset(destination + index, dark ? EMU_DEBUG_CHECKER_DARK : EMU_DEBUG_CHECKER_LIGHT, 3);
            destination[index + 3] = 255;
        }
    }
}

void update_savestates_data(void)
{
    emu_savestates_generation++;

    for (int i = 0; i < 5; i++)
    {
        emu_savestates[i].rom_name[0] = 0;
        SafeDeleteArray(emu_savestates_screenshots[i].data);
        emu_savestates_screenshots[i].width = 0;
        emu_savestates_screenshots[i].height = 0;
        emu_savestates_screenshots[i].size = 0;
    }

    if (emu_is_empty())
        return;

    for (int i = 0; i < 5; i++)
    {
        const char* dir = get_configurated_dir(config_emulator.savestates_dir_option, config_emulator.savestates_path.c_str());
        char adam_state_path[4096];
        bool adam = gearcoleco->GetMachine() == GC_MACHINE_ADAM;

        if (adam && !emu_adam_get_state_path(i + 1, adam_state_path,
            sizeof(adam_state_path)))
            continue;

        if (!(adam ? gearcoleco->GetSaveStateHeader(-1, adam_state_path, &emu_savestates[i]) :
            gearcoleco->GetSaveStateHeader(i + 1, dir, &emu_savestates[i])))
            continue;

        if ((emu_savestates[i].screenshot_size > 0) &&
            (emu_savestates[i].screenshot_size == (size_t)emu_savestates[i].screenshot_width *
            emu_savestates[i].screenshot_height * 4))
        {
            emu_savestates_screenshots[i].data = new u8[emu_savestates[i].screenshot_size];
            emu_savestates_screenshots[i].size = emu_savestates[i].screenshot_size;
    
            bool loaded;

            if (adam)
                loaded = gearcoleco->GetSaveStateScreenshot(-1, adam_state_path, &emu_savestates_screenshots[i]);
            else
                loaded = gearcoleco->GetSaveStateScreenshot(i + 1, dir, &emu_savestates_screenshots[i]);

            if (!loaded || (emu_savestates_screenshots[i].size != (size_t)emu_savestates_screenshots[i].width * emu_savestates_screenshots[i].height * 4))
                SafeDeleteArray(emu_savestates_screenshots[i].data);
        }
    }
}
