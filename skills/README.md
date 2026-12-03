# Gearcoleco Agent Skills

[Agent Skills](https://agentskills.io/) for the Gearcoleco ColecoVision / Super Game Module emulator MCP server. These skills teach AI agents how to effectively use Gearcoleco's MCP tools for debugging and ROM hacking tasks.

## Prerequisites

All skills require the **Gearcoleco emulator** running as an MCP server. The emulator must be configured in your AI client (Claude Code, Codex, etc.) so the agent can access the MCP tools.

See [MCP_README.md](../MCP_README.md) for complete setup instructions (STDIO, HTTP, Claude Code, Codex).

## Installation

The recommended way to install the skills is using the [`skills`](https://skills.sh/docs) CLI, which requires no prior installation:

```bash
npx skills add drhelius/gearcoleco
```

Or install a specific skill:

```bash
npx skills add drhelius/gearcoleco --skill gearcoleco-debugging
npx skills add drhelius/gearcoleco --skill gearcoleco-romhacking
```

This downloads and configures the skills for use with your AI agent. See the [skills CLI reference](https://skills.sh/docs/cli) for more details.

Claude Code, Codex and GitHub Copilot CLI can also install the [Gearcoleco plugin](../MCP_README.md#plugin), which adds these
skills and sets up the MCP server in one step.

## Available Skills

### gearcoleco-debugging

**Purpose**: Game development, debugging, and tracing of ColecoVision and Super Game Module games.

**What it covers**:
- Loading ROMs and debug symbols
- Z80 CPU register and flag inspection (AF, BC, DE, HL, IX, IY, SP, PC, interrupt mode)
- Setting execution, read, write, and range breakpoints across memory areas (rom_ram, vram, vdp_reg)
- IRQ breakpoints (RESET, NMI, INT)
- Stepping through code (into, over, out, frame, run-to)
- Execution tracing with interleaved hardware events (VDP, PSG, AY-3-8910, I/O ports, SGM)
- Hardware inspection: VDP (registers, status, modes), SN76489 PSG, AY-3-8910 SGM PSG
- Sprite viewer (32 sprites with images)
- Screenshot capture
- Call stack analysis
- Organizing debug sessions with symbols, bookmarks, and watches

**Key MCP tools used**: `debug_pause`, `debug_step_into`, `debug_step_over`, `debug_step_out`, `set_breakpoint`, `toggle_irq_breakpoints`, `get_z80_status`, `get_disassembly`, `get_call_stack`, `get_trace_log`, `get_vdp_registers`, `get_vdp_status`, `get_psg_status`, `get_ay8910_status`, `list_sprites`, `add_symbol`, `get_screenshot`

**Example prompts**:
- "Find the VBlank interrupt handler and analyze what it does"
- "Set a breakpoint at $0066 and step through the NMI handler"
- "The game has corrupted graphics - diagnose the issue"
- "Trace the sprite update routine and explain the algorithm"

### gearcoleco-romhacking

**Purpose**: Creating modifications, cheats, translations, and ROM hacks for ColecoVision and Super Game Module games.

**What it covers**:
- Memory search workflows (capture -> change -> compare cycle)
- Finding game variables (lives, health, score, position)
- Creating cheats (infinite lives, score modification, etc.)
- Text and string discovery for translations
- Sprite and graphics data location via VRAM inspection
- Data table and structure reverse engineering
- SGM RAM inspection and memory mapping awareness
- Save state management for safe experimentation
- Fast forwarding to reach specific game states

**Key MCP tools used**: `memory_search_capture`, `memory_search`, `memory_find`, `read_memory`, `write_memory`, `set_breakpoint`, `add_memory_watch`, `add_memory_bookmark`, `save_state`, `load_state`, `toggle_fast_forward`, `get_screenshot`, `list_sprites`, `get_sprite_image`, `controller_button`

**Example prompts**:
- "Find the lives counter and give me infinite lives"
- "Search for the score variable in memory"
- "Find all text strings in the ROM for translation"
- "Locate the sprite data for the player character"
