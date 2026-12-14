# Einstein Puzzle

A 64-bit Windows 10 and Windows 11 edition of the logic game Einstein Puzzle 2.0. The board, the hints, and the mouse controls follow the original. The window is a normal resizable program: it can be moved, minimized, restored, and shown full screen on the monitor that holds it, without changing that monitor's resolution. The picture can follow the Windows app theme, or stay light or dark, and the Colors, Circles, Triangles, and Diamonds sets can switch to high-contrast patterns. Tile sets can be changed during a game, including a set you import yourself. A wrong move can end the game, or you can turn that off and undo.

![A game about two fifths complete](docs/play.png)

Based on Einstein Puzzle 2.0 by Flowix.

Copyright (C) 2003-2005 Alexander Babichev, Flowix  
Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

Licensed under GNU GPL version 2 or later. See [LICENSE](LICENSE).  
Development assisted by Cursor and Grok.

## Download

To play without building, download [Einstein.exe](https://github.com/mumaguma/einstein/releases/latest/download/Einstein.exe). That 64-bit file is the whole game. Save it and run it on 64-bit Windows 10 or Windows 11. No installer and no extra runtime are required. Windows may ask you to confirm the first launch. The game stores settings, scores, saves, and imported tile sets in `%APPDATA%\EinsteinPuzzle`.

## Play

Each row is one set of six symbols, and each symbol appears once in that row. Left-click a small symbol to place it. Right-click it to rule it out. Hints on the right and along the bottom describe how symbols share columns. Right-click a hint to set it aside, and use Switch to see those hints again.

Options can follow the Windows app theme, or lock light or dark mode. A wrong move can end the game, or you can turn that off and undo. Using undo keeps the game out of the hall of fame. Built-in tile sets include digits, letters, roman numerals, dice, colors, circles, triangles, diamonds, operators, animals, houses, flags, sports, cards, ranks, and planets. Tile sets can be swapped during a game. The same set cannot occupy two rows.

## Custom tile sets

In Options, choose Import folder or Import zip. The folder, or the zip itself, or one folder inside the zip, needs:

- `name.txt`, one line, the name shown in the list
- `1.png` through `6.png`, in that order

Each file must be a PNG, square, with a side from 128 to 1024 pixels. Give the pictures a transparent background so they sit on the tile. A solid background is accepted, and it will cover the tile.

The game copies the set into `%APPDATA%\EinsteinPuzzle\sets`. Deleting that set's folder there removes it. If a saved game names a set that is no longer there, that row falls back to its default set.

Options includes a volume slider. A button click, placing a tile, ruling a tile out, winning, and losing each play their own sound.

Settings, scores, saves, and imported sets are stored in `%APPDATA%\EinsteinPuzzle`.

## Build

The release binary is one 64-bit `Einstein.exe`. It does not need MinGW, MSYS2, or the Visual C++ redistributable on the computer that plays the game. 64-bit Windows 10 and Windows 11 already provide the Universal C Runtime.

### MSYS2 MinGW-w64 UCRT

Install [MSYS2](https://www.msys2.org/), then in the UCRT64 shell:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja
cmake -S . -B out -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out
```

The link line uses `-static-libgcc`, `-static-libstdc++`, and a static `winpthread`, plus static SDL2, SDL_ttf, and a FreeType build without HarfBuzz, PNG, bzip2, or Brotli.

### Visual Studio Build Tools

CMake and the Visual Studio 2026 (or 2022) C++ tools also work. The project sets the static multithreaded CRT.

```bat
cmake -S . -B out -G "Visual Studio 18 2026" -A x64
cmake --build out --config Release
```

`out\Release\logic-test.exe` checks that generated puzzles are solvable and minimal.

## Package

`packaging/einstein.wxs` is a WiX skeleton for an MSI that installs the same exe and a Start menu shortcut. If `candle` and `light` are on PATH, CMake adds a target named `einstein-msi`.

## Source

https://github.com/mumaguma/einstein
