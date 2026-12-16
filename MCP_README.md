# Gearcoleco MCP Server

Gearcoleco includes a built-in [Model Context Protocol](https://modelcontextprotocol.io/introduction) (MCP) server that enables AI-assisted debugging through AI agents like Claude Code, Codex and similar.

This server provides tools for ColecoVision and Coleco ADAM development, ROM hacking, reverse engineering, and debugging through standardized MCP protocols.

## Downloads

These MCP Bundles (`.mcpb`) package Gearcoleco with its MCP server configuration for MCP clients that install bundles, and are the packages published to the [MCP Registry](https://registry.modelcontextprotocol.io/). Claude Code and Codex use a regular Gearcoleco build instead, see [Quick Start](#quick-start).

<table>
  <thead>
    <tr>
      <th>Platform</th>
      <th>Architecture</th>
      <th>Download Link</th>
    </tr>
  </thead>
  <tbody>
    <tr>
      <td rowspan="2"><strong>Windows</strong></td>
      <td>x64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-windows-x64.mcpb">Gearcoleco-1.8.2-mcpb-windows-x64.mcpb</a></td>
    </tr>
    <tr>
      <td>ARM64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-windows-arm64.mcpb">Gearcoleco-1.8.2-mcpb-windows-arm64.mcpb</a></td>
    </tr>
    <tr>
      <td rowspan="2"><strong>macOS</strong></td>
      <td>x64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-macos-x64.mcpb">Gearcoleco-1.8.2-mcpb-macos-x64.mcpb</a></td>
    </tr>
    <tr>
      <td>ARM64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-macos-arm64.mcpb">Gearcoleco-1.8.2-mcpb-macos-arm64.mcpb</a></td>
    </tr>
    <tr>
      <td rowspan="2"><strong>Linux</strong></td>
      <td>x64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-linux-x64.mcpb">Gearcoleco-1.8.2-mcpb-linux-x64.mcpb</a></td>
    </tr>
    <tr>
      <td>ARM64</td>
      <td><a href="https://github.com/drhelius/Gearcoleco/releases/download/1.8.2/Gearcoleco-1.8.2-mcpb-linux-arm64.mcpb">Gearcoleco-1.8.2-mcpb-linux-arm64.mcpb</a></td>
    </tr>
  </tbody>
</table>

## Features

- Full debugger access: pause, continue, step into/over/out, step frame, reset
- Memory inspection across all memory areas: BIOS, RAM, SGM RAM, VRAM, ROM
- Just-in-time disassembly with symbols and bank resolution
- Z80 CPU register read/write
- Hardware state inspection: TMS9918 VDP registers/status, SN76489 PSG, AY-3-8910 (SGM)
- Sprite listing and PNG image capture
- Debug symbols management (load, add, remove, list, look up)
- Disassembler bookmarks and call stack inspection
- Memory editor: bookmarks, watches, memory search, byte finding
- Trace logger: CPU instructions, VDP, PSG, AY-3-8910, I/O, input, SGM, mapper, EEPROM, and SRAM events
- Profiler: per-function call counts, calls per frame, and inclusive/exclusive cycle statistics
- Rewind (time travel debugging)
- Screenshot capture as base64-encoded PNG
- Mixed stereo audio with sample ranges for each emulator update
- Video recording to AVI files (MJPEG, uncompressed or PNG compressed video with PCM audio)
- Save state management (5 slots)
- Controller input (directional, keypad 0-9, *, #, blue, purple, left/right buttons)
- Effective input state inspection, including pending tap releases
- ADAM key map: per-game bindings, host key presses through the map, and the keyboard mapper
- Fast forward control
- GUI integration (works with or without the GUI running)
- Two transport modes: STDIO (for AI tool integration) and HTTP (for remote access)

## Transport Modes

### STDIO Mode
The server communicates through standard input/output using JSON-RPC 2.0 messages. This is the recommended mode for AI tool integration (Claude Code, Codex, etc.).

### HTTP Mode
The server listens for HTTP POST requests on a configurable port (default: 7777). Useful for remote connections or custom tooling.

### Headless Mode
Run the emulator without a GUI, using only the MCP server for control. Ideal for automated testing and CI/CD.

Headless mode keeps the emulated screen and audio available to MCP without opening a window or a host audio device.

A save state can be loaded at launch too, with `--load-state 1` for slot 1 or `--load-state FILE` for a state file; run `gearcoleco --help` for the full list.

Headless mode is debug mode without rendering, so the debug output settings apply: screenshots use the output overscan from the **Debug** menu instead of the one in the **Video** menu. By default, overscan is disabled. Headless instances read this setting from the configuration file, so set it in the GUI with debug enabled. The same setting applies when the MCP server runs alongside the GUI, because MCP always runs in debug mode.

### Pause When Inactive
While the MCP server is running, the emulator keeps running when its window loses focus, even with **Pause When Inactive** enabled in the **Emulator** menu. The setting keeps its value and applies again once the server stops.

### Start Paused

Starting the MCP server keeps the saved **Enable** setting of the **Debug** menu, so an agent can play without the debugger. The tools that need it turn it on: `debug_pause`, the step and frame tools, `debug_run_to_cursor`, `set_breakpoint`, `set_breakpoint_range`, `toggle_irq_breakpoints` when enabling and `set_profiler` `start`. Breakpoints and the profiler leave the game running or paused as it was. `debug_continue`, `debug_reset` and `stop_at_start` work without it. Turning the debugger on changes that setting, which is saved on exit, so the next launch opens with the debugger too. Loads and resets follow **Start Paused** in the **Emulator** menu: with it off (the default) the game runs, with it on emulation stops before the first instruction, in the debugger when it is on. `load_media`, `start_adam` and `debug_reset` take an optional `stop_at_start` to choose for one call, and their answers say whether emulation is `paused`.

### Concurrent Clients

The HTTP server accepts repeated valid MCP initialization requests. All connected clients control the same Gearcoleco instance. Individual HTTP requests are serialized, but multi-request debugging workflows are not atomic. Concurrent agents can interfere with each other through pauses, resets, breakpoints, memory writes, media loads, and save states.

For independent agent tasks, run one Gearcoleco instance per agent on a unique HTTP port. Use `--headless` and give each instance its own portable application directory so its configuration and runtime files are isolated:

```bash
./gearcoleco --mcp-http --headless --portable --mcp-http-port 7778
```

The `--portable` option stores configuration and user data beside the application. Alternatively, create an empty `portable.ini` beside the executable in each application directory. On macOS, place it next to each `.app` bundle.

### Result Format

Tool results are compact JSON, which takes the least of an agent's context; images such as screenshots stay images. Add `--mcp-pretty` to indent the JSON when you read it yourself.

## MCP Tool Router

By default, Gearcoleco exposes every MCP tool directly. This avoids nested tool discovery in clients that already defer MCP schemas, including Claude Code.

Add `--mcp-router` to expose a compact set of high-frequency tools directly and route advanced debugger tools through lightweight discovery tools. This reduces MCP context while preserving access to the full debugger surface.

Direct tools in routed mode: `load_media`, `start_adam`, `get_media_info`, `get_adam_status`, `list_adam_media`, `debug_pause`, `debug_continue`, `debug_step_into`, `debug_get_status`, `get_z80_status`, `read_memory`, `write_memory`, `get_disassembly`, `set_breakpoint`, `get_screenshot`, `get_audio_samples`, `controller_button`, and `adam_keyboard`.

Router tools:

- `search_tools` finds direct and routed tools by `query` (words that must all match, or an exact tool name), by `category`, or both. Each match has `name`, `description` and `direct` for a direct tool; with 5 matches or fewer each also has its `inputSchema`, and an exact name match always has it, listed first before the other matches. A `category` search adds the category's description.
- `execute_tool` runs a routed tool by `name` with its `arguments`. An unknown name answers with a hint to search, and arguments that don't fit the tool's schema answer with its `inputSchema`.

Example routed call:

```json
{
  "name": "get_vdp_status",
  "arguments": {}
}
```

Without `--mcp-router`, call every MCP tool directly.

## Quick Start

Get a desktop build of Gearcoleco from the [downloads](README.md#downloads) or [build it from source](README.md#build-instructions). In the examples below, replace `/path/to/gearcoleco` with the full path to the executable:

- **macOS:** `/Applications/Gearcoleco.app/Contents/MacOS/gearcoleco`
- **Linux:** `/path/to/gearcoleco`
- **Windows:** `C:/path/to/gearcoleco.exe`

### Plugin

The Gearcoleco plugin sets up the MCP server and installs the [Agent Skills](skills/README.md) in one step. It finds
Gearcoleco by itself, see the [plugin requirements](https://github.com/drhelius/agent-plugins#requirements).

- **Claude Code:**

  ```bash
  claude plugin marketplace add drhelius/agent-plugins
  claude plugin install gearcoleco@drhelius
  ```

- **Codex:**

  ```bash
  codex plugin marketplace add drhelius/agent-plugins
  codex plugin add gearcoleco@drhelius
  ```

- **GitHub Copilot CLI:**

  ```bash
  copilot plugin marketplace add drhelius/agent-plugins
  copilot plugin install gearcoleco@drhelius
  ```

Use the manual setup below for HTTP mode, options such as `--headless` or `--mcp-router`, or other clients.

### STDIO Mode with Claude Code

1. **Add the Gearcoleco MCP server** using the CLI:

   ```bash
   claude mcp add --transport stdio --scope user gearcoleco -- /path/to/gearcoleco --mcp-stdio
   ```

   Everything after `--` is passed to Gearcoleco untouched. `--scope user` makes the server available in all your projects. Use `--scope local` (the default) to add it only to the current project, or `--scope project` to share it through a `.mcp.json` file in the project root:

   ```json
   {
     "mcpServers": {
       "gearcoleco": {
         "command": "/path/to/gearcoleco",
         "args": ["--mcp-stdio"]
       }
     }
   }
   ```

   Claude Code asks for approval the first time it uses a server from `.mcp.json`.

2. **Verify the server was added**:

   ```bash
   claude mcp list
   ```

3. **Start debugging**: Start Claude Code and ask about the game state. Gearcoleco launches when the session starts. Run `/mcp` inside Claude Code to check the server status or reconnect it.

### STDIO Mode with Codex

The Codex CLI, IDE extension, and desktop app share the same MCP configuration, so you only need to add the server once.

1. **Add the Gearcoleco MCP server** using the CLI:

   ```bash
   codex mcp add gearcoleco -- /path/to/gearcoleco --mcp-stdio
   ```

   Or add it to `~/.codex/config.toml`:

   ```toml
   [mcp_servers.gearcoleco]
   command = "/path/to/gearcoleco"
   args = ["--mcp-stdio"]
   ```

   To use the server only in one project, add the same table to `.codex/config.toml` in that project. Codex loads project configuration only for trusted projects. In TOML, write Windows paths with forward slashes or in single quotes.

2. **Verify the server was added**:

   ```bash
   codex mcp list
   ```

3. **Start debugging**: Start Codex and ask about the game state. Gearcoleco launches when the session starts. Type `/mcp` in the Codex CLI to see the active servers.

### HTTP Mode

1. **Start the emulator manually** with HTTP transport:

   ```bash
   ./gearcoleco --mcp-http
   ```

   The default endpoint is `http://127.0.0.1:7777/mcp`.

   To use a custom port:

   ```bash
   ./gearcoleco --mcp-http --mcp-http-port 3000
   ```

   To bind to a custom address, set a bearer token first:

   ```bash
   GEARCOLECO_MCP_HTTP_TOKEN="change-this-token" ./gearcoleco --mcp-http --mcp-http-address 0.0.0.0 --mcp-http-port 3000
   ```

   Clients must connect using the server's actual interface address, such as `http://192.168.1.50:3000/mcp`, not `0.0.0.0` or a spoofed loopback address.

   You can also start the server using the "MCP" menu in the GUI.

2. **Configure bearer-token authentication**:

   Set `GEARCOLECO_MCP_HTTP_TOKEN` before starting HTTP mode. Authentication is optional for loopback binds and required for wildcard or other non-loopback binds.

   macOS and Linux:

   ```bash
   GEARCOLECO_MCP_HTTP_TOKEN="change-this-token" ./gearcoleco --mcp-http
   ```

   Windows PowerShell:

   ```powershell
   $env:GEARCOLECO_MCP_HTTP_TOKEN = "change-this-token"
   .\gearcoleco.exe --mcp-http
   ```

   Windows Command Prompt:

   ```cmd
   set GEARCOLECO_MCP_HTTP_TOKEN=change-this-token
   gearcoleco.exe --mcp-http
   ```

3. **Configure Claude Code**:

   ```bash
   claude mcp add --transport http --scope user gearcoleco http://127.0.0.1:7777/mcp
   ```

   If the server uses a bearer token, add the header:

   ```bash
   claude mcp add --transport http --scope user gearcoleco http://127.0.0.1:7777/mcp \
     --header "Authorization: Bearer change-this-token"
   ```

   In a shared `.mcp.json`, read the token from the environment instead of committing it:

   ```json
   {
     "mcpServers": {
       "gearcoleco": {
         "type": "http",
         "url": "http://127.0.0.1:7777/mcp",
         "headers": {
           "Authorization": "Bearer ${GEARCOLECO_MCP_HTTP_TOKEN}"
         }
       }
     }
   }
   ```

4. **Or configure Codex**:

   ```bash
   codex mcp add gearcoleco --url http://127.0.0.1:7777/mcp
   ```

   If the server uses a bearer token, Codex reads it from an environment variable, so set `GEARCOLECO_MCP_HTTP_TOKEN` in the environment where Codex runs too:

   ```bash
   codex mcp add gearcoleco --url http://127.0.0.1:7777/mcp --bearer-token-env-var GEARCOLECO_MCP_HTTP_TOKEN
   ```

   The equivalent `~/.codex/config.toml` entry:

   ```toml
   [mcp_servers.gearcoleco]
   url = "http://127.0.0.1:7777/mcp"
   bearer_token_env_var = "GEARCOLECO_MCP_HTTP_TOKEN"
   ```

5. **Start a new Claude Code or Codex session** and start debugging

> **Note:** The MCP HTTP Server must be running standalone before connecting the AI client.
> **Security:** Without `GEARCOLECO_MCP_HTTP_TOKEN`, HTTP mode starts only on a loopback address. Wildcard and other non-loopback binds are refused. `Host` and browser `Origin` values are matched to the connection's actual destination address to prevent DNS rebinding and address spoofing.

## Usage Examples

Once configured, you can ask your AI assistant:

### Basic Commands

- "What game is currently loaded?"
- "Load the ROM at /path/to/game.col"
- "Show me the current CPU registers"
- "Read 16 bytes from RAM starting at offset 0x0000"
- "Set a breakpoint at address 0x0038"
- "Pause execution and show me all sprites"
- "Step through the next 5 instructions"
- "Capture a screenshot of the current frame"
- "Record a video of the next 600 frames to /path/to/clip.avi"
- "Tap keypad 1 on player 1 controller"

### Advanced Debugging Workflows

- "Find the interrupt handler, analyze what it does, and add symbols for the subroutines it calls"
- "Inspect the TMS9918 sprite attribute table, list active sprites, and capture the sprite images"
- "Locate the routine that updates score digits in RAM and add memory watches for those addresses"
- "Trace CPU instructions and VDP writes for one frame, then summarize the rendering flow"
- "Compare SGM RAM before and after this routine runs and identify what data structure changed"
- "Profile the game for a few seconds, then tell me which functions use the most CPU time per frame and what they do"

## Available MCP Tools

This is the full tool catalog. By default the server lists every tool to the client, and the agent calls each one by its name. With `--mcp-router`, the client sees only the direct tools listed in [MCP Tool Router](#mcp-tool-router) plus `search_tools` and `execute_tool`. Every other tool below still works the same, with the same arguments, but through those two: `search_tools` finds it by words, by its router category or by its exact name, with its input schema when 5 or fewer tools match or the name is exact, and `execute_tool` calls it with its `name` and `arguments`.

### Execution Control
| Tool | Description |
|------|-------------|
| `debug_pause` | Pause emulation |
| `debug_continue` | Continue emulation. Without the debugger it resumes a paused game and leaves the debugger off |
| `debug_step_into` | Step one instruction |
| `debug_step_over` | Step over calls |
| `debug_step_out` | Step out of current call |
| `debug_step_frame` | Step one or more frames. Optional `frames` is 1-1000 (default 1). Optional `mode` is `async` (default, returns after scheduling) or `sync` (returns after all requested frames complete at VBlank). Use `mode: "sync"` when issuing dependent tool calls. |
| `debug_reset` | Reset the active ColecoVision or ADAM machine; optional `stop_at_start` stops emulation before the first instruction, in the debugger when it is on (default: the Start Paused setting), the answer has `paused` |
| `debug_get_status` | Get current debug state |

### CPU & Registers
| Tool | Description |
|------|-------------|
| `get_z80_status` | Get Z80 CPU registers, flags, interrupt state |
| `write_z80_register` | Write to a Z80 register |

### Memory Operations
| Tool | Description |
|------|-------------|
| `list_memory_areas` | List available memory editor areas |
| `read_memory` | Read bytes from a memory area |
| `write_memory` | Write bytes to a memory area |

### Disassembly & Debugging
| Tool | Description |
|------|-------------|
| `get_disassembly` | Disassemble address range with symbols |
| `debug_run_to_cursor` | Run to a specific address |
| `add_disassembler_bookmark` / `remove_disassembler_bookmark` | Manage bookmarks |
| `list_disassembler_bookmarks` | List all bookmarks |
| `add_symbol` / `remove_symbol` | Manage debug symbols |
| `load_symbols` | Load symbols from file |
| `list_symbols` | List all symbols |
| `lookup_symbol_by_name` | Find all exact-name symbol matches |
| `lookup_symbol_at_address` | Find symbol at bank/address |
| `get_call_stack` | Get current call stack |

### Profiler
| Tool | Description |
|------|-------------|
| `set_profiler` | Start, stop, or reset the function profiler |
| `get_profiler_data` | Read per-function call counts and cycle statistics |

`set_profiler` takes `action` (`start`, `stop`, `reset`). `start` turns the debugger on and opens the Profiler debugger window and `stop` closes it. Statistics are only collected while the window is visible (in headless mode, while started), starting on the next frame.

`get_profiler_data` returns `collecting`, `window_open`, `total_cycles`, `frame_cycles`, `frames`, `function_count`, and per-function `name`, `symbol` (`manual`, `prebuilt`, `auto`, or `none`), `bank`, `address`, `type`, `calls`, `calls_per_frame`, `inclusive_cycles`, `inclusive_percent`, `exclusive_cycles`, `exclusive_percent`, `average_cycles`, `min_cycles`, and `max_cycles`. Optional `sort` (`inclusive`, `exclusive`, `calls`, `average`, `max`; highest first), `count` (default 50, max 1000), and `filter` (name or hex address substring).

### Breakpoints
| Tool | Description |
|------|-------------|
| `set_breakpoint` | Set breakpoint (rom_ram, vram, vdp_reg) |
| `set_breakpoint_range` | Set breakpoint on address range |
| `remove_breakpoint` | Remove a breakpoint |
| `list_breakpoints` | List all breakpoints |
| `toggle_irq_breakpoints` | Enable/disable IRQ breakpoints |

### Hardware Status
| Tool | Description |
|------|-------------|
| `get_vdp_registers` | Get all 8 TMS9918 VDP register values and decoded fields |
| `get_vdp_status` | Get VDP status flags, mode, render state |
| `get_psg_status` | Get SN76489 PSG channel state |
| `get_ay8910_status` | Get AY-3-8910 SGM sound chip state |
| `get_adam_status` | Get ADAM firmware, MIOC/control, boot, and live CPU map state |
| `get_adamnet_status` | Get ADAMnet controller, active transfer, PCB/DCBs, and keyboard state |
| `get_media_info` | Get the active machine, cartridge, firmware, and ADAM media information |
| `list_adam_media` | List four ADAM core media slots plus desktop persistence paths |
| `get_adam_printer_output` | Read the captured ADAM printer spool as text and hex |
| `clear_adam_printer_output` | Clear the captured ADAM printer spool |

### Sprites, Screen and Audio
| Tool | Description |
|------|-------------|
| `list_sprites` | List TMS9918 sprite attributes |
| `get_sprite_image` | Capture sprite as PNG |
| `get_screenshot` | Capture screen as PNG |
| `get_audio_samples` | Read recent audio as WAV, PCM or statistics with per-update sample ranges |
| `start_video_recording` | Start recording video and audio to an AVI file |
| `stop_video_recording` | Stop recording and finalize the AVI file |

`start_video_recording` writes MJPEG, uncompressed or PNG compressed video with 16-bit PCM audio. Only the resulting `file_path` is returned; the video stays on disk. It takes optional `file_path` (absolute; if omitted, an automatic name in the configured video recordings directory), `scale` (1-20), `aspect_ratio` (`screen`, `square`, `4:3`, `16:9`, `16:10`), and `quality` (`low`, `medium`, `high`, `lossless`, `lossless_compressed`). `lossless` is uncompressed; `lossless_compressed` stores PNG frames, much smaller but playable only with FFmpeg based players. Given options update the recording settings, same as the GUI menu. `screen` follows the display aspect ratio, which uses square pixels while debugging. When a shader preset is active outside debug mode, the shader output is recorded at the output window size and `scale` and `aspect_ratio` are ignored. Frames are recorded only while the emulator runs, so continue or step execution before stopping.

`stop_video_recording` finalizes the file and returns `file_path` and the number of recorded `frames`.

#### Reading audio by update

`get_audio_samples` reads the mixed stereo output without running the emulator or consuming samples. Pausing preserves the history. The server keeps up to two seconds or 512 executed updates, whichever fills first.

- `duration_ms` selects the most recent 1–2000 ms (default 500).
- `after_update` selects all retained updates after a previous `last_update`. Use it instead of `duration_ms`. Each client can keep its own cursor.
- `format` selects `wav` (default) for a WAV file, `pcm` for headerless interleaved signed 16-bit little-endian samples, or `stats` for JSON only. WAV and PCM return an MCP audio block alongside the JSON metadata.

To isolate a change, pause and call `get_audio_samples` with `{"format":"stats"}`. If `last_update` is 42, run `debug_step_frame` with `{"frames":3,"mode":"sync"}`, then call `get_audio_samples` with `{"after_update":42,"format":"pcm"}`. Use the new `last_update` for the next read. An empty `updates` array means no new samples or updates are available.

Each entry in `updates` gives the `update` ID, the emulator's `frame` counter after execution, and `frame_completed`. A partial update can produce zero samples. The zero-based `offset` and the length `count` refer to individual 16-bit values in the returned audio data, excluding any WAV header. For example, `offset: 1472` and `count: 1470` mean 735 left/right pairs starting at byte 2944. A nonzero `source_offset` tells how many values were skipped at the start of the first update. `sample_count` counts individual values and `sample_frames` counts stereo pairs at `sample_rate` Hz.

For delta reads, `truncated` means older data fell out of the buffer. `discontinuity` means history was cleared, for example by reset, state load or rewind. In either case, treat the returned samples as a new sequence. Start with a fresh cursor whenever the server restarts.

`stats` reports `silent` and each channel's absolute `peak`, `rms` in sample units and `clipped` count at either full-scale limit. `balance` ranges from −1 (left only) to +1 (right only), with 0 for equal RMS or silence.

### Media & State Management
| Tool | Description |
|------|-------------|
| `list_recent_media` | List the 15 most recent cartridge or ADAM media files opened by Gearcoleco |
| `start_adam` | Start a firmware-only ADAM SmartWriter session; optional `stop_at_start` as in `debug_reset` |
| `load_media` | Load a cartridge or ADAM `.ddp`/`.dsk`/`.zip`/`.m3u` file; optional `stop_at_start` as in `debug_reset` |
| `load_bios` | Load a BIOS or firmware file and save its path. Types: `os7` (ColecoVision BIOS, default), `eos`, and `smartwriter` |
| `list_save_state_slots` | List save state slots |
| `select_save_state_slot` | Select active slot |
| `save_state` / `load_state` | Save/load state |
| `save_state_file` / `load_state_file` | Save/load state at an explicit file path |
| `set_fast_forward_speed` | Set fast forward multiplier |
| `toggle_fast_forward` | Toggle fast forward |
| `get_rewind_status` | Get rewind buffer status |
| `rewind_seek` | Seek to rewind snapshot |

### Tracing
| Tool | Description |
|------|-------------|
| `get_trace_log` | Read formatted trace lines using absolute sequence pagination |
| `set_trace_log` | Configure shared memory or disk capture with exact event filters |

`get_trace_log` returns `total_entries`, monotonic `total_logged`, `oldest_sequence`, actual `start`, `next_sequence`, `count`, `overrun`, and `lines`. Omit `start` for the latest 100 retained entries, or use a negative value to start that many entries from the retained tail. An expired start clamps to the oldest retained entry with `overrun=true`; a current or future start returns an empty page without changing its identity.

`set_trace_log` accepts `output` (`memory` or `disk`), `memory_size` (`100K`, `500K`, `1M`, `2M`, `5M`), `disk_size` (`10MB`, `50MB`, `100MB`, `250MB`, `500MB`, `1GB`, `unbounded`), and an `output_path` directory. Omitting `filters` selects CPU instructions and interrupts. Disk capture uses a 100K staging ring, flushes continuously, stops on staging overflow or the configured complete-line size limit, and reports write/flush/close failures.

Exact filters are `cpu.instructions`, `cpu.interrupts`, `vdp.registers`, `vdp.interrupts`, `vdp.status`, `vdp.sprites`, `vdp.sprite_budget`, `vdp.sprite_limit`, `vdp.missed_vblank`, `vdp.timing`, `vdp.vram`, `psg.tone`, `psg.volume`, `psg.noise`, `ay8910.registers`, `ay8910.tone`, `ay8910.noise_mixer`, `ay8910.volume`, `ay8910.envelope`, `ay8910.io`, `io.reads`, `io.writes`, `input.reads`, `input.writes`, `sgm.control`, `adam.map`, `adam.commands`, `adam.dma`, `adam.errors`, `mapper.banks`, `mapper.eeprom`, and `mapper.sram`. Filters must be non-empty, unique, and exact. `vdp.sprite_budget` records one entry per active line with the number of sprites on that line against the per-line limit (4 on the TMS9918A, or the F18A sprite limit register), flagging lines that hit the limit and how many sprites were dropped; `vdp.sprite_limit` records only the lines that hit the limit. Unlike `vdp.sprites`, which only reports when the fifth-sprite status flag gets set, these streams report every line. `vdp.missed_vblank` logs each frame where the Z80 access set with `vblank_watch_address` (hex) and `vblank_watch_operation` (`read`, `write`, or `read_write`) did not happen before the VDP VBlank (when the frame flag is set and the NMI is raised if enabled), with the number of consecutive misses; the first VBlank after starting, changing the watch, resetting, or loading a state only arms the check. Both parameters persist and keep their current values when omitted. Cycle values use the core master clock; `RESET` denotes a clock discontinuity while absolute sequence identity remains monotonic.

### Controller Input
| Tool | Description |
|------|-------------|
| `controller_button` | Press/release controller buttons (directional, keypad, yellow/red, blue/purple) |
| `adam_keyboard` | Press, release, or tap a semantic ADAM keyboard key |
| `controller_macro` | Run ordered `tap`, `press`, `release`, and `wait` input commands |
| `get_input_state` | Get effective pressed buttons and pending tap releases |
| `host_key` | Press, release or tap a host key through the ADAM key map, as the host keyboard would; while the keyboard mapper is open it goes to the mapper. Host keys are USB HID names (`a`, `up`, `f1`, `left_shift`...) |
| `get_key_map` | Get the ADAM key map: `enabled` (key mapping on), `mapper_open`, the per-game `.keys` `file`, the `user` bindings, the `global` bindings of `ADAM.keys` (all games), `remapped` host keys with what they drive now, and the `unreachable` ADAM keys |
| `set_key_binding` | Bind a `host` key to `keys` for this game and save its `.keys` file (with nothing loaded, for all games in `ADAM.keys`): one ADAM key, up to 4 joined with `+`, `none`, or `default` to drop the binding |
| `set_key_mapping` | Turn the game's key mapping on or off with `enabled`; off, every host key types its **ADAM > Keyboard** key |
| `open_key_mapper` / `close_key_mapper` | Open the full screen keyboard mapper (ADAM stops until it closes), or close it and save the game's bindings |

### Memory Editor
| Tool | Description |
|------|-------------|
| `select_memory_range` / `get_memory_selection` / `set_memory_selection_value` | Range operations |
| `add_memory_bookmark` / `remove_memory_bookmark` / `list_memory_bookmarks` | Bookmark management |
| `add_memory_watch` / `remove_memory_watch` / `list_memory_watches` | Watch management |
| `memory_search_capture` / `memory_search` / `memory_find` | Search values, hex bytes, or text |

## Hardware Resources

The MCP server also exposes hardware reference documents via `resources/list` and `resources/read`:

| Resource URI | Description |
|--------------|-------------|
| `gearcoleco://hardware/colecovision` | Memory map, I/O ports, controllers, SGM RAM windows, breakpoint areas |
| `gearcoleco://hardware/adam` | ADAM firmware, MIOC/control map, ADAMnet PCB/DCBs, media, keyboard, and trace filters |
| `gearcoleco://hardware/tms9918a` | VDP registers, status flags, VRAM tables, sprites |
| `gearcoleco://hardware/sn76489` | Base SN76489 PSG channels and write model |
| `gearcoleco://hardware/super_game_module` | SGM RAM mapping, ADAM compatibility, and AY-3-8910 port summary |

## How MCP Works in Gearcoleco

The MCP server runs alongside the emulator GUI in a background thread.

- The emulator GUI remains fully functional while MCP tools are connected.
- Commands from the AI client are queued and executed on the emulator thread.
- Both GUI and MCP share the same emulator state.
- Changes made through MCP are reflected in the debugger UI and vice versa.

## Architecture

### STDIO Transport

```text
+-----------------+                    +------------------+
| Claude Code /   |       stdio        | Gearcoleco       |
| Codex           |<------------------>| MCP Server       |
| (AI Client)     |       pipes        | (background)     |
+-----------------+                    +------------------+
  |                                      |
  +---- launches ---------------------->|
                 | shared state
                 v
              +------------------+
              | Emulator Core    |
              | + GUI Window     |
              +------------------+
```

### HTTP Transport

```text
+-----------------+                    +------------------+
| Claude Code /   |  HTTP port 7777    | Gearcoleco       |
| Codex           |<------------------>| MCP HTTP Server  |
| (AI Client)     |                    | (listener)       |
+-----------------+                    +------------------+
                 |
                 | shared state
                 v
              +------------------+
              | Emulator Core    |
              | + GUI Window     |
              +------------------+
```
