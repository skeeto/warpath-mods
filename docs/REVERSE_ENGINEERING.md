# How this mod works — a reverse-engineering writeup

This document explains how the mod was built, with no source for the game in
hand. It's meant to be followed by someone with general programming experience
but little reverse-engineering background — the same starting point the author
had.

The whole thing breaks into three problems:

1. **Find the game's own functions** for "invest in one industry" and for "is a
   player docked at a planet", and learn how to call them.
2. **Get our code running inside the game** without modifying its executable.
3. **Add buttons** to the game's existing dialogs and wire them up.

---

## 0. The target

- File: `Warpath21stCentury.exe`, the 2006 re-release (521,216 bytes).
- Format: 32-bit x86 PE, built with **Microsoft MFC / MSVC C++**. Image base
  `0x00400000`. No packing, no obfuscation, no anti-debugging — about as
  approachable as a closed-source binary gets.
- Imports: `USER32`, `GDI32`, `WINMM`, `COMCTL32`, `MSVCRT`, `SHELL32`, and the
  game's own `SRNet.dll`.

All addresses below are for that exact build (preferred base `0x00400000`). If
your `.exe` differs, the addresses will too — re-derive them with the same
method.

## Tools

- **[capstone](https://www.capstone-engine.org/) + [pefile](https://github.com/erocarrera/pefile)**
  driven from Python (via [uv](https://docs.astral.sh/uv/)) for all the static
  analysis. These do the disassembly and PE parsing; everything in
  [`../tools/`](../tools) is built on them. This is fully scriptable and
  reproducible, which matters more than a fancy UI.
- **IDA Freeware** is handy for interactive browsing, but the 7.0 freeware build
  has no IDAPython and no headless mode, so it stayed a read-only aid; the real
  work is in the scripts.
- **MSVC x86** (Visual Studio, "Desktop development with C++") to build the
  32-bit DLL. A 64-bit-only toolchain (e.g. stock MinGW-w64) can't produce the
  32-bit DLL the game needs.

## 1. Finding the functions

### Anchor strings

The fastest way into an unknown binary is its strings. The game is full of
user-facing text, and tooltips/labels sit right next to the code that uses them.
[`tools/recon.py`](../tools/recon.py) locates anchor strings and then finds the
code that references them by scanning the image for the 4-byte little-endian
address of each string (an `x86` `push imm32` of a string pointer).

The investment tooltips were the thread to pull:

```
"Invest in defense to help planet fight off attacks."
"Invest in agriculture to boost planet's population ..."
"Invest in factories to boost production."
"Invest in space ports to give yourself a place to recharge."
"Invest in mining to make planet self-sufficient."
"Invest in education to improve quality of production."
"Invest in the selected category."
"Investment failed, cat:"   /  "Investing this much:"
```

Six industries, plus an internal log string `"Investment failed, cat:"` — that
`cat` (category) parameter is the giveaway that one function invests in a single
numbered category.

### Disassemble outward from the anchors

[`tools/wdis.py`](../tools/wdis.py) is an annotating disassembler: give it an
address range and it prints instructions, resolves call targets, and inlines any
string or imported-function a given instruction references. [`tools/callers.py`](../tools/callers.py)
does the reverse — finds everything that calls a given address.

Tracing the manual **Invest** button click handler gave the whole chain:

- The button passes a fixed amount `0x7530` (30000) and the screen's currently
  selected category to a per-category invest routine.
- That routine validates affordability, clamps to the per-category cap, deducts
  the money, commits, and redraws.
- The low-level commit literally bounds-checks the category: `cmp ecx, 6 /
  jge fail` — confirming the six industries are simply codes **0–5**.

The function worth calling turned out to be one level up from the button:

```c
// __cdecl  (caller cleans the stack)
void investChecked(int player, int amount, int category);   // 0x00414E52
```

It derives the planet from the player's own location and **no-ops unless the
player is docked**, so it's safe to call blindly. That makes "Invest All" just:

```c
int p = *(int*)0x00472DB0;             // current player index
for (int cat = 0; cat < 6; cat++)
    ((void(__cdecl*)(int,int,int))0x00414E52)(p, 0x7530, cat);
```

### Mirroring Auto-Shopper

The game already has an **Auto-Shopper** that auto-buys on arrival — the exact
shape of the requested Auto-Investor. Its toggle is trivially simple:

```
0x0042E2C7: mov dword [0x0047027C], 0   ; "Auto-Shopper Disengaged."
0x0042E2DD: mov dword [0x0047027C], 1   ; "Auto-Shopper Engaged."
```

So `0x0047027C` is a plain on/off flag, read on planet arrival. The Auto-Investor
uses its own flag and, on each new dock, runs the same Invest-All loop.

### The address map

| Address | What it is |
| --- | --- |
| `0x00414E52` | `__cdecl investChecked(player, amount, category)` — invest one industry, self-guards on "docked" |
| `0x00414D75` | low-level commit `commit(player, planet, amount, category)`; bounds-checks `0 ≤ category < 6` |
| `0x004047B4` | `__cdecl statusMsg(text, color)` — the on-screen status message ("…Engaged.") |
| `0x00419DA9` | `__cdecl showHelp(text)` — sets the status-bar flyby help text |
| `0x0041A389` | picture-button factory (creates the game's `WS_CHILD` picture buttons) |
| `0x00472DB0` | int: current player index |
| `0x0047027C` | int: Auto-Shopper on/off flag (the pattern Auto-Investor mirrors) |
| `0x0049E220` / `0x0049E210` | per-player current planet / dock-state arrays (stride `0x120`) |

Per-click amount is `0x7530` (30000), which equals the per-category cap; one
"click" tops an industry up to full (affordability permitting).

## 2. Getting code into the process: a `winmm.dll` proxy

We don't modify the `.exe`. Instead we use **DLL proxying**: the game imports
`winmm.dll`, and Windows looks for it in the application directory first, so a
`winmm.dll` we place beside the game is loaded instead of the system one. Our
DLL must still provide everything the game expects from winmm, so it **forwards**
every winmm export to the real library.

Two traps bit us, both worth knowing:

1. **You cannot just `LoadLibrary("C:\\Windows\\System32\\winmm.dll")` to reach
   the real one.** Windows keys loaded modules by base name, and *we* are already
   loaded as `winmm.dll`, so that call hands back our own module — leading to a
   crash (a call through a null/again-ourselves pointer). The fix is to forward
   to a **renamed copy**, `winmmreal.dll`, created from the system winmm.
   `install.bat` makes that copy; [`tools/gen_forwarders.py`](../tools/gen_forwarders.py)
   generates [`src/forwarders.h`](../src/forwarders.h), a list of linker
   `/export:NAME=winmmreal.NAME` directives — one per winmm export. (`SRNet.dll`
   imports winmm by *ordinal* `#2`, so ordinals are preserved too.)

2. **Match the architecture.** On 64-bit Windows the *32-bit* winmm is in
   `C:\Windows\SysWOW64`, not `System32` (which holds the 64-bit one). Copying
   the wrong one yields `0xC000007B` (bad image format) at launch.

The mod itself is small: in `DllMain` it spawns a thread that waits for the
game's main window, then subclasses it and starts a 150 ms timer. Everything the
mod does runs on the game's UI thread (from that subclass), so calling game
functions is thread-safe.

## 3. Adding the buttons

The game's picture buttons are **real child-window controls** (the factory at
`0x0041A389` calls MFC's `CWnd::Create` with `WS_CHILD | WS_VISIBLE`). That's the
good case: we can find a dialog by one of its known control IDs and add our own
child button to it.

- The **investment dialog** is identified by `GetDlgItem(w, 0x7EA)` (its Invest
  button); the **cockpit panel** by `GetDlgItem(w, 0x801)` (Auto-Shopper).
- On the timer, we scan our process's windows for those IDs and inject an
  owner-drawn button positioned relative to the reference control — *right* of
  Invest, *above* Auto-Shopper. (Initial geometry was captured by a one-shot
  layout-dumping debug build, then hard-coded as relative offsets.)
- The parent dialog is subclassed with `SetWindowSubclass` to receive the
  buttons' `WM_DRAWITEM` (we draw them, space-themed) and `WM_COMMAND` (clicks).
- Each button is itself subclassed to show **native status-bar help** on hover,
  by calling the game's own `showHelp` (`0x00419DA9`) — the same status bar the
  stock buttons use.

Because the buttons live and die with the game's dialogs, the timer simply
re-injects them whenever a dialog reappears; an idempotency check keeps it from
adding duplicates.

## Reproducing the analysis

```bat
uv pip install -r tools/requirements.txt
set WARPATH_EXE=C:\path\to\Warpath21stCentury.exe

uv run python tools/recon.py            REM anchor strings + xrefs
uv run python tools/wdis.py 0x00414E52  REM disassemble a function
uv run python tools/callers.py 0x00414E52   REM who calls it
uv run python tools/gen_forwarders.py   REM regenerate src/forwarders.h
```

Then `cd src && build.bat`. See [`src/warpath_mod.c`](../src/warpath_mod.c) for
the fully commented implementation.
