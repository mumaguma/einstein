// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#pragma once

#include <SDL.h>

#include <string>

struct GlyphStyle {
    bool dark = false;
    bool highContrast = false;
    SDL_Color ink{20, 20, 20, 255};
};

// Bright ink used by the digits / letters / roman / operators sets.
SDL_Color builtinSetInk(const std::string& setId);

// Paints one built-in symbol into the current render target, in a 256x256 box.
void paintBuiltinGlyph(SDL_Renderer* renderer, const std::string& setId, int symbol, const GlyphStyle& style);

const char* builtinSetName(const std::string& setId);
bool isBuiltinSet(const std::string& setId);
