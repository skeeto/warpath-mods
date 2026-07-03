# Warpath 21st Century Invest-All & Auto-Investor Mod

A tiny quality-of-life mod for [**Warpath: 21st Century**][warpath] (the
freeware re-release of Warpath 97). It adds two long-requested investment
conveniences without modifying the game executable:

- **Invest All**: one click invests in all six industries on the current
  planet, instead of the usual eleven clicks. Appears as a button on the
  investment screen, and on the **F9** hotkey.

- **Auto-Investor**: a toggle (off by default). When on, automatically
  invest in all six industries on each planetary visit, the investing
  equivalent of the built-in Auto-Shopper. Appears as a toggle button
  above Auto-Shopper in the cockpit panel, and on the **F10** hotkey.

Both buttons use the game's own status bar for their hover help, so they
feel native.

> The mod ships as a drop-in `winmm.dll` proxy. `Warpath21stCentury.exe`
> is **never modified**, and installing and uninstalling is just adding or
> removing this file.

## Requirements

- Windows (the game is 32-bit/x86; the mod is built to match).
- The original **Warpath 21st Century** install.

## Install

Copy **`winmm.dll`** (e.g. from the [release](#downloads)) into your
Warpath folder, the one containing `Warpath21stCentury.exe`. That's it.

The game loads `winmm.dll`, a Windows system library. The mod replaces it
with a proxy that adds the new features and forwards everything else to
the original system DLL.

## Uninstall

Delete `winmm.dll`.

## Build

You will need the x86 (32-bit) flavor of [w64devkit][], then:

    $ make

Producing `winmm.dll`.

See [`docs/REVERSE_ENGINEERING.md`](docs/REVERSE_ENGINEERING.md) for how
the mod works and how the addresses were found, and [`tools/`](tools/) for
the analysis scripts (including `gen_forwarders.py`, which regenerates the
winmm export-forwarding table).

## Downloads

See the repository's **Releases** for a ready-to-drop-in `winmm.dll`.


[w64devkit]: https://github.com/skeeto/w64devkit
[warpath]: http://www.synthetic-reality.com/warpath32.htm
