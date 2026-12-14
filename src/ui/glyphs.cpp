// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "glyphs.hpp"

#include <cmath>
#include <vector>

namespace {

constexpr float S = 256.f;

SDL_Color rgb(Uint8 r, Uint8 g, Uint8 b) { return SDL_Color{r, g, b, 255}; }

void fillPoly(SDL_Renderer* r, const SDL_FPoint* pts, int n, SDL_Color c) {
    if (n < 3)
        return;
    std::vector<SDL_Vertex> verts(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        verts[static_cast<size_t>(i)].position = pts[i];
        verts[static_cast<size_t>(i)].color = c;
        verts[static_cast<size_t>(i)].tex_coord = SDL_FPoint{0, 0};
    }
    std::vector<int> idx;
    idx.reserve(static_cast<size_t>(n - 2) * 3);
    for (int i = 1; i < n - 1; ++i) {
        idx.push_back(0);
        idx.push_back(i);
        idx.push_back(i + 1);
    }
    SDL_RenderGeometry(r, nullptr, verts.data(), n, idx.data(), static_cast<int>(idx.size()));
}

void fillCircle(SDL_Renderer* r, float cx, float cy, float rad, SDL_Color c) {
    constexpr int N = 28;
    SDL_FPoint pts[N];
    for (int i = 0; i < N; ++i) {
        const float a = static_cast<float>(i) / N * 6.2831853f;
        pts[i] = SDL_FPoint{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
    }
    fillPoly(r, pts, N, c);
}

void fillEllipse(SDL_Renderer* r, float cx, float cy, float rx, float ry, SDL_Color c) {
    constexpr int N = 28;
    SDL_FPoint pts[N];
    for (int i = 0; i < N; ++i) {
        const float a = static_cast<float>(i) / N * 6.2831853f;
        pts[i] = SDL_FPoint{cx + std::cos(a) * rx, cy + std::sin(a) * ry};
    }
    fillPoly(r, pts, N, c);
}

void fillRect(SDL_Renderer* r, float x, float y, float w, float h, SDL_Color c) {
    SDL_FPoint pts[4] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    fillPoly(r, pts, 4, c);
}

void thickLine(SDL_Renderer* r, float x1, float y1, float x2, float y2, float width, SDL_Color c) {
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.001f)
        return;
    const float px = -dy / len * (width * 0.5f);
    const float py = dx / len * (width * 0.5f);
    SDL_FPoint pts[4] = {
        {x1 + px, y1 + py},
        {x2 + px, y2 + py},
        {x2 - px, y2 - py},
        {x1 - px, y1 - py},
    };
    fillPoly(r, pts, 4, c);
}

void roundRect(SDL_Renderer* r, float x, float y, float w, float h, float rad, SDL_Color c) {
    fillRect(r, x + rad, y, w - 2 * rad, h, c);
    fillRect(r, x, y + rad, w, h - 2 * rad, c);
    fillCircle(r, x + rad, y + rad, rad, c);
    fillCircle(r, x + w - rad, y + rad, rad, c);
    fillCircle(r, x + rad, y + h - rad, rad, c);
    fillCircle(r, x + w - rad, y + h - rad, rad, c);
}

SDL_Color palette(int symbol) {
    switch (symbol) {
    case 1: return rgb(226, 59, 47);
    case 2: return rgb(240, 122, 20);
    case 3: return rgb(230, 184, 0);
    case 4: return rgb(31, 157, 85);
    case 5: return rgb(40, 175, 255);
    default: return rgb(172, 32, 108);
    }
}

void pattern(SDL_Renderer* r, int symbol, SDL_Color ink) {
    const float m = 36.f;
    const float w = 18.f;
    if (symbol == 1) {
        for (float x = m; x < S - m; x += 36.f)
            thickLine(r, x, m, x, S - m, w, ink);
    } else if (symbol == 2) {
        for (float y = m; y < S - m; y += 36.f)
            thickLine(r, m, y, S - m, y, w, ink);
    } else if (symbol == 3) {
        for (float o = -S; o < S; o += 42.f)
            thickLine(r, m + o, S - m, S - m + o, m, w, ink);
    } else if (symbol == 4) {
        for (float o = -S; o < S; o += 42.f)
            thickLine(r, m + o, m, S - m + o, S - m, w, ink);
    } else if (symbol == 5) {
        pattern(r, 3, ink);
        pattern(r, 4, ink);
    } else {
        pattern(r, 1, ink);
        pattern(r, 2, ink);
    }
}

void strokeRoundRect(SDL_Renderer* r, float x, float y, float w, float h, float rad, float thickness, SDL_Color c) {
    if (thickness <= 0.f || w <= 0.f || h <= 0.f)
        return;
    const float t = std::min(thickness, std::min(w, h) * 0.45f);
    const float rr = std::min(rad, std::min(w, h) * 0.5f);
    fillRect(r, x + rr, y, w - 2.f * rr, t, c);
    fillRect(r, x + rr, y + h - t, w - 2.f * rr, t, c);
    fillRect(r, x, y + rr, t, h - 2.f * rr, c);
    fillRect(r, x + w - t, y + rr, t, h - 2.f * rr, c);
    auto corner = [&](float cx, float cy, float a0, float a1) {
        constexpr int N = 14;
        const float mid = rr - t * 0.5f;
        const float half = t * 0.55f;
        for (int i = 0; i < N; ++i) {
            const float a = a0 + (a1 - a0) * (static_cast<float>(i) + 0.5f) / static_cast<float>(N);
            fillCircle(r, cx + std::cos(a) * mid, cy + std::sin(a) * mid, half, c);
        }
    };
    constexpr float PI = 3.14159265f;
    corner(x + rr, y + rr, PI, PI * 1.5f);
    corner(x + w - rr, y + rr, PI * 1.5f, PI * 2.f);
    corner(x + w - rr, y + h - rr, 0.f, PI * 0.5f);
    corner(x + rr, y + h - rr, PI * 0.5f, PI);
}

SDL_Color setAccent(const std::string& setId) {
    if (setId == "digits")
        return rgb(0, 190, 255); // bright cyan-blue
    if (setId == "letters")
        return rgb(70, 210, 70); // vivid green
    if (setId == "roman")
        return rgb(220, 70, 255); // vivid magenta-violet
    if (setId == "operators")
        return rgb(255, 160, 20); // bright amber
    return rgb(240, 240, 240);
}

void dice(SDL_Renderer* r, int symbol, SDL_Color ink, bool dark) {
    const SDL_Color rim = dark ? rgb(170, 174, 182) : rgb(108, 112, 120);
    strokeRoundRect(r, 30.f, 30.f, 196.f, 196.f, 36.f, 14.f, rim);
    const float p[3] = {68.f, 128.f, 188.f};
    auto pip = [&](int i, int j) { fillCircle(r, p[i], p[j], 18.f, ink); };
    switch (symbol) {
    case 1: pip(1, 1); break;
    case 2: pip(0, 0); pip(2, 2); break;
    case 3: pip(0, 0); pip(1, 1); pip(2, 2); break;
    case 4: pip(0, 0); pip(2, 0); pip(0, 2); pip(2, 2); break;
    case 5: pip(0, 0); pip(2, 0); pip(1, 1); pip(0, 2); pip(2, 2); break;
    default: pip(0, 0); pip(0, 1); pip(0, 2); pip(2, 0); pip(2, 1); pip(2, 2); break;
    }
}

void roman(SDL_Renderer* r, int symbol, SDL_Color ink) {
    auto stem = [&](float x) { thickLine(r, x, 48.f, x, 208.f, 22.f, ink); };
    auto vee = [&](float x) {
        thickLine(r, x - 28.f, 48.f, x, 208.f, 20.f, ink);
        thickLine(r, x + 28.f, 48.f, x, 208.f, 20.f, ink);
    };
    if (symbol == 1) stem(128.f);
    else if (symbol == 2) { stem(96.f); stem(160.f); }
    else if (symbol == 3) { stem(72.f); stem(128.f); stem(184.f); }
    else if (symbol == 4) { stem(78.f); vee(156.f); }
    else if (symbol == 5) vee(128.f);
    else { vee(96.f); stem(176.f); }
}

void operators(SDL_Renderer* r, int symbol, SDL_Color ink) {
    const float t = 26.f;
    if (symbol == 1) {
        thickLine(r, 48, 128, 208, 128, t, ink);
        thickLine(r, 128, 48, 128, 208, t, ink);
    } else if (symbol == 2) {
        thickLine(r, 48, 128, 208, 128, t, ink);
    } else if (symbol == 3) {
        thickLine(r, 56, 56, 200, 200, t, ink);
        thickLine(r, 200, 56, 56, 200, t, ink);
    } else if (symbol == 4) {
        fillCircle(r, 128, 58, 16, ink);
        thickLine(r, 58, 128, 198, 128, t, ink);
        fillCircle(r, 128, 198, 16, ink);
    } else if (symbol == 5) {
        thickLine(r, 48, 100, 208, 100, t, ink);
        thickLine(r, 48, 156, 208, 156, t, ink);
    } else {
        thickLine(r, 48, 100, 208, 100, t, ink);
        thickLine(r, 48, 156, 208, 156, t, ink);
        thickLine(r, 188, 48, 68, 208, 18, ink);
    }
}

void animals(SDL_Renderer* r, int symbol, SDL_Color) {
    const SDL_Color black = rgb(32, 28, 28);
    const SDL_Color white = rgb(255, 252, 246);
    const SDL_Color pink = rgb(255, 138, 166);
    const SDL_Color cream = rgb(255, 224, 186);
    auto eye = [&](float x, float y) {
        fillCircle(r, x, y, 11, white);
        fillCircle(r, x + 2, y + 1, 5, black);
    };
    if (symbol == 1) {
        const SDL_Color fur = rgb(232, 126, 42);
        const SDL_Color dark = rgb(168, 72, 22);
        fillEllipse(r, 128, 198, 70, 40, fur);
        SDL_FPoint earL[3] = {{72, 124}, {98, 28}, {136, 112}};
        SDL_FPoint earR[3] = {{184, 124}, {158, 28}, {120, 112}};
        fillPoly(r, earL, 3, dark);
        fillPoly(r, earR, 3, dark);
        fillCircle(r, 100, 78, 16, pink);
        fillCircle(r, 156, 78, 16, pink);
        fillCircle(r, 128, 132, 62, fur);
        fillEllipse(r, 128, 152, 30, 22, cream);
        eye(106, 122);
        eye(150, 122);
        fillCircle(r, 128, 150, 8, pink);
    } else if (symbol == 2) {
        const SDL_Color fur = rgb(150, 96, 52);
        const SDL_Color ear = rgb(112, 68, 36);
        fillEllipse(r, 128, 196, 78, 42, fur);
        fillEllipse(r, 78, 108, 28, 46, ear);
        fillEllipse(r, 178, 108, 28, 46, ear);
        fillCircle(r, 128, 124, 58, fur);
        fillEllipse(r, 128, 150, 34, 24, cream);
        eye(108, 114);
        eye(148, 114);
        fillCircle(r, 128, 146, 10, black);
        fillEllipse(r, 128, 168, 14, 10, rgb(214, 64, 72));
    } else if (symbol == 3) {
        const SDL_Color body = rgb(46, 132, 214);
        const SDL_Color wing = rgb(24, 86, 168);
        fillEllipse(r, 118, 150, 78, 46, body);
        fillEllipse(r, 132, 156, 36, 22, wing);
        fillCircle(r, 176, 118, 28, body);
        SDL_FPoint beak[3] = {{196, 112}, {238, 124}, {196, 140}};
        fillPoly(r, beak, 3, rgb(242, 176, 32));
        eye(182, 110);
        fillEllipse(r, 52, 150, 22, 14, wing);
    } else if (symbol == 4) {
        const SDL_Color body = rgb(242, 112, 48);
        fillEllipse(r, 132, 136, 78, 46, body);
        SDL_FPoint tail[3] = {{48, 136}, {92, 86}, {92, 186}};
        fillPoly(r, tail, 3, rgb(214, 72, 36));
        fillEllipse(r, 150, 100, 28, 16, rgb(255, 176, 64));
        fillEllipse(r, 118, 150, 36, 18, rgb(255, 214, 170));
        eye(176, 122);
    } else if (symbol == 5) {
        const SDL_Color shell = rgb(46, 150, 78);
        const SDL_Color dark = rgb(24, 102, 52);
        fillEllipse(r, 128, 146, 78, 58, shell);
        fillEllipse(r, 128, 146, 48, 34, dark);
        thickLine(r, 128, 100, 128, 190, 8, rgb(186, 230, 150));
        thickLine(r, 78, 146, 178, 146, 8, rgb(186, 230, 150));
        fillCircle(r, 196, 168, 18, rgb(92, 176, 86));
        fillCircle(r, 64, 176, 14, rgb(92, 176, 86));
        fillCircle(r, 86, 196, 12, rgb(92, 176, 86));
        fillCircle(r, 168, 198, 12, rgb(92, 176, 86));
        eye(206, 160);
    } else {
        const SDL_Color fur = rgb(236, 236, 232);
        fillEllipse(r, 128, 176, 58, 48, fur);
        fillEllipse(r, 96, 78, 18, 52, fur);
        fillEllipse(r, 160, 78, 18, 52, fur);
        fillEllipse(r, 96, 70, 8, 28, pink);
        fillEllipse(r, 160, 70, 8, 28, pink);
        fillCircle(r, 128, 150, 40, fur);
        eye(114, 146);
        eye(146, 146);
        fillCircle(r, 128, 162, 7, pink);
    }
}

void houses(SDL_Renderer* r, int symbol) {
    const SDL_Color wall = palette(symbol);
    const SDL_Color roof = rgb(40, 40, 48);
    const SDL_Color door = rgb(255, 236, 180);
    if (symbol == 1) {
        fillRect(r, 58, 120, 140, 100, wall);
        SDL_FPoint top[3] = {{40, 124}, {128, 40}, {216, 124}};
        fillPoly(r, top, 3, roof);
        fillRect(r, 112, 160, 32, 60, door);
    } else if (symbol == 2) {
        fillRect(r, 88, 48, 80, 172, wall);
        fillRect(r, 78, 40, 100, 22, roof);
        fillRect(r, 112, 150, 32, 70, door);
    } else if (symbol == 3) {
        fillRect(r, 28, 130, 200, 90, wall);
        fillRect(r, 20, 112, 216, 24, roof);
        fillRect(r, 112, 160, 36, 60, door);
    } else if (symbol == 4) {
        fillRect(r, 48, 110, 160, 110, wall);
        fillCircle(r, 128, 78, 48, roof);
        fillCircle(r, 128, 150, 22, door);
    } else if (symbol == 5) {
        fillRect(r, 48, 120, 150, 100, wall);
        SDL_FPoint top[3] = {{36, 124}, {120, 48}, {210, 124}};
        fillPoly(r, top, 3, roof);
        fillRect(r, 64, 64, 22, 50, roof);
        fillRect(r, 108, 160, 34, 60, door);
    } else {
        fillRect(r, 78, 90, 100, 130, wall);
        SDL_FPoint top[3] = {{64, 96}, {128, 24}, {192, 96}};
        fillPoly(r, top, 3, roof);
        fillRect(r, 112, 150, 32, 70, door);
        fillCircle(r, 128, 120, 12, door);
    }
}

void flags(SDL_Renderer* r, int symbol) {
    const float x = 28, y = 58, w = 200, h = 140;
    if (symbol == 1) {
        fillRect(r, x, y, w, h, rgb(255, 255, 255));
        fillCircle(r, 128, 128, 40, rgb(188, 0, 45));
    } else if (symbol == 2) {
        fillRect(r, x, y, w, h, rgb(218, 41, 28));
        fillRect(r, 108, 78, 40, 100, rgb(255, 255, 255));
        fillRect(r, 68, 108, 120, 40, rgb(255, 255, 255));
    } else if (symbol == 3) {
        fillRect(r, x, y, w, h, rgb(0, 82, 147));
        fillRect(r, 88, y, 36, h, rgb(254, 204, 0));
        fillRect(r, x, 110, w, 36, rgb(254, 204, 0));
    } else if (symbol == 4) {
        fillRect(r, x, y, w, h / 2, rgb(255, 255, 255));
        fillRect(r, x, y + h / 2, w, h / 2, rgb(215, 20, 26));
        SDL_FPoint tri[3] = {{x, y}, {x + 100, y + h / 2}, {x, y + h}};
        fillPoly(r, tri, 3, rgb(17, 69, 126));
    } else if (symbol == 5) {
        fillRect(r, x, y, w, h, rgb(0, 106, 78));
        fillCircle(r, 108, 128, 42, rgb(244, 42, 65));
    } else {
        fillRect(r, x, y, w, h, rgb(128, 0, 32));
        fillRect(r, x, y, 42, h, rgb(255, 255, 255));
        for (int i = 0; i < 7; ++i) {
            const float yy = y + i * 20.f;
            SDL_FPoint tooth[3] = {{x + 42, yy}, {x + 78, yy + 10}, {x + 42, yy + 20}};
            fillPoly(r, tooth, 3, rgb(255, 255, 255));
        }
    }
    thickLine(r, x, y, x + w, y, 4, rgb(20, 20, 20));
    thickLine(r, x, y + h, x + w, y + h, 4, rgb(20, 20, 20));
    thickLine(r, x, y, x, y + h, 4, rgb(20, 20, 20));
    thickLine(r, x + w, y, x + w, y + h, 4, rgb(20, 20, 20));
}

void pentagon(SDL_Renderer* r, float cx, float cy, float rad, float rot, SDL_Color c) {
    SDL_FPoint pts[5];
    for (int i = 0; i < 5; ++i) {
        const float a = rot + static_cast<float>(i) * 6.2831853f / 5.f;
        pts[i] = SDL_FPoint{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
    }
    fillPoly(r, pts, 5, c);
}

void sports(SDL_Renderer* r, int symbol, SDL_Color) {
    const SDL_Color black = rgb(28, 28, 32);
    const SDL_Color white = rgb(248, 248, 246);
    if (symbol == 1) {
        fillCircle(r, 128, 128, 86, black);
        fillCircle(r, 128, 128, 76, white);
        pentagon(r, 128, 128, 28, -1.57f, black);
        for (int i = 0; i < 5; ++i) {
            const float a = -1.57f + static_cast<float>(i) * 6.2831853f / 5.f;
            pentagon(r, 128 + std::cos(a) * 62.f, 128 + std::sin(a) * 62.f, 16, a, black);
        }
    } else if (symbol == 2) {
        const SDL_Color frame = rgb(196, 48, 42);
        fillEllipse(r, 112, 108, 62, 74, frame);
        fillEllipse(r, 112, 108, 44, 54, rgb(226, 236, 214));
        thickLine(r, 112, 62, 112, 154, 6, white);
        thickLine(r, 78, 108, 146, 108, 6, white);
        thickLine(r, 86, 78, 138, 138, 6, white);
        thickLine(r, 138, 78, 86, 138, 6, white);
        fillRect(r, 100, 168, 24, 58, rgb(92, 58, 32));
        fillCircle(r, 196, 64, 18, rgb(186, 176, 32));
        fillCircle(r, 190, 58, 14, rgb(236, 220, 64));
    } else if (symbol == 3) {
        thickLine(r, 64, 36, 168, 196, 16, rgb(120, 72, 36));
        fillEllipse(r, 176, 206, 42, 16, rgb(176, 186, 196));
        fillRect(r, 150, 186, 36, 14, rgb(210, 214, 220));
        fillCircle(r, 196, 86, 16, black);
        fillCircle(r, 196, 86, 12, white);
    } else if (symbol == 4) {
        fillRect(r, 36, 168, 184, 52, rgb(46, 140, 72));
        fillRect(r, 52, 48, 18, 168, white);
        fillRect(r, 186, 48, 18, 168, white);
        fillRect(r, 52, 48, 152, 16, white);
        for (float x = 78; x < 180; x += 22.f)
            thickLine(r, x, 64, x, 168, 4, rgb(210, 210, 214));
        thickLine(r, 70, 100, 186, 100, 4, rgb(210, 210, 214));
        thickLine(r, 70, 136, 186, 136, 4, rgb(210, 210, 214));
    } else if (symbol == 5) {
        fillRect(r, 58, 36, 28, 176, rgb(214, 48, 42));
        fillRect(r, 108, 36, 28, 176, rgb(36, 104, 196));
        fillRect(r, 62, 78, 20, 16, black);
        fillRect(r, 112, 78, 20, 16, black);
        fillCircle(r, 72, 214, 16, rgb(214, 48, 42));
        fillCircle(r, 122, 214, 16, rgb(36, 104, 196));
        thickLine(r, 168, 40, 196, 200, 10, rgb(96, 96, 104));
        thickLine(r, 196, 48, 214, 208, 10, rgb(96, 96, 104));
        fillCircle(r, 196, 200, 8, rgb(196, 48, 42));
        fillCircle(r, 214, 208, 8, rgb(36, 104, 196));
    } else {
        const SDL_Color frame = rgb(196, 40, 48);
        fillCircle(r, 74, 168, 40, black);
        fillCircle(r, 74, 168, 26, rgb(226, 230, 234));
        fillCircle(r, 74, 168, 8, black);
        fillCircle(r, 188, 168, 40, black);
        fillCircle(r, 188, 168, 26, rgb(226, 230, 234));
        fillCircle(r, 188, 168, 8, black);
        thickLine(r, 74, 168, 128, 96, 12, frame);
        thickLine(r, 128, 96, 188, 132, 12, frame);
        thickLine(r, 128, 96, 168, 96, 12, frame);
        thickLine(r, 188, 168, 168, 96, 12, black);
        fillRect(r, 118, 78, 28, 12, rgb(36, 104, 196));
        fillCircle(r, 176, 84, 8, black);
    }
}

void fillStar(SDL_Renderer* r, float cx, float cy, float outer, SDL_Color c) {
    const float inner = outer * 0.42f;
    for (int i = 0; i < 5; ++i) {
        const float a0 = -1.5707963f + i * 6.2831853f / 5.f;
        const float a1 = a0 + 3.14159265f / 5.f;
        const float a2 = a0 + 6.2831853f / 5.f;
        SDL_FPoint left[3] = {
            {cx, cy},
            {cx + std::cos(a0) * outer, cy + std::sin(a0) * outer},
            {cx + std::cos(a1) * inner, cy + std::sin(a1) * inner},
        };
        SDL_FPoint right[3] = {
            {cx, cy},
            {cx + std::cos(a1) * inner, cy + std::sin(a1) * inner},
            {cx + std::cos(a2) * outer, cy + std::sin(a2) * outer},
        };
        fillPoly(r, left, 3, c);
        fillPoly(r, right, 3, c);
    }
}

void club(SDL_Renderer* r, float cx, float cy, float scale, SDL_Color c) {
    const float leaf = scale * 0.34f;
    fillCircle(r, cx, cy - scale * 0.28f, leaf, c);
    fillCircle(r, cx - scale * 0.32f, cy + scale * 0.08f, leaf, c);
    fillCircle(r, cx + scale * 0.32f, cy + scale * 0.08f, leaf, c);
    SDL_FPoint stem[3] = {
        {cx - scale * 0.14f, cy + scale * 0.18f},
        {cx + scale * 0.14f, cy + scale * 0.18f},
        {cx, cy + scale * 0.72f},
    };
    fillPoly(r, stem, 3, c);
}

void cards(SDL_Renderer* r, int) {
    const SDL_Color edge = rgb(36, 32, 28);
    const SDL_Color paper = rgb(250, 247, 240);
    const SDL_Color black = rgb(28, 24, 22);
    roundRect(r, 28, 14, 200, 228, 22, edge);
    roundRect(r, 40, 26, 176, 204, 16, paper);
    club(r, 128, 188, 58, black);
}

void chevron(SDL_Renderer* r, float y, SDL_Color gold) {
    thickLine(r, 86, y + 34, 128, y, 13, gold);
    thickLine(r, 170, y + 34, 128, y, 13, gold);
}

void ranks(SDL_Renderer* r, int symbol) {
    const SDL_Color edge = rgb(32, 40, 28);
    const SDL_Color cloth = rgb(64, 82, 52);
    const SDL_Color gold = rgb(228, 184, 58);
    roundRect(r, 62, 22, 132, 212, 18, edge);
    roundRect(r, 72, 32, 112, 192, 14, cloth);
    if (symbol <= 3) {
        const float top = symbol == 1 ? 104.f : symbol == 2 ? 86.f : 68.f;
        const float step = 40.f;
        for (int i = 0; i < symbol; ++i)
            chevron(r, top + i * step, gold);
        return;
    }
    const int stars = symbol - 3;
    const float outer = stars == 1 ? 40.f : stars == 2 ? 28.f : 22.f;
    if (stars == 1)
        fillStar(r, 128, 128, outer, gold);
    else if (stars == 2) {
        fillStar(r, 128, 96, outer, gold);
        fillStar(r, 128, 164, outer, gold);
    } else {
        fillStar(r, 128, 78, outer, gold);
        fillStar(r, 128, 132, outer, gold);
        fillStar(r, 128, 186, outer, gold);
    }
}

void crater(SDL_Renderer* r, float x, float y, float rad, SDL_Color c) {
    fillCircle(r, x, y, rad, c);
}

void planets(SDL_Renderer* r, int symbol) {
    if (symbol == 1) {
        const SDL_Color body = rgb(168, 164, 158);
        const SDL_Color pit = rgb(112, 108, 102);
        fillCircle(r, 128, 128, 62, body);
        crater(r, 104, 108, 14, pit);
        crater(r, 150, 136, 18, pit);
        crater(r, 112, 158, 10, pit);
    } else if (symbol == 2) {
        fillCircle(r, 128, 128, 70, rgb(236, 214, 150));
        fillEllipse(r, 112, 118, 36, 16, rgb(250, 236, 196));
        fillEllipse(r, 146, 150, 28, 12, rgb(214, 176, 96));
    } else if (symbol == 3) {
        fillCircle(r, 128, 128, 70, rgb(48, 122, 214));
        fillEllipse(r, 108, 112, 26, 16, rgb(62, 168, 86));
        fillEllipse(r, 148, 146, 30, 18, rgb(46, 150, 78));
        fillEllipse(r, 128, 78, 22, 8, rgb(236, 244, 248));
    } else if (symbol == 4) {
        fillCircle(r, 128, 128, 64, rgb(196, 78, 46));
        fillEllipse(r, 128, 78, 28, 10, rgb(236, 220, 200));
        fillCircle(r, 108, 146, 10, rgb(140, 48, 32));
    } else if (symbol == 5) {
        const float radius = 86.f;
        fillCircle(r, 128, 128, radius, rgb(214, 154, 86));
        auto band = [&](float dy, float thick, SDL_Color c) {
            const float half = std::sqrt(std::max(0.f, radius * radius - dy * dy)) - 8.f;
            if (half > 8.f)
                thickLine(r, 128 - half, 128 + dy, 128 + half, 128 + dy, thick, c);
        };
        band(-40, 16, rgb(236, 206, 150));
        band(-12, 18, rgb(176, 96, 48));
        band(18, 14, rgb(244, 228, 196));
        band(42, 12, rgb(168, 88, 42));
        fillEllipse(r, 156, 142, 16, 10, rgb(186, 64, 42));
    } else {
        const SDL_Color body = rgb(230, 204, 140);
        const SDL_Color ring = rgb(214, 186, 120);
        constexpr int steps = 28;
        for (int i = steps / 2; i < steps; ++i) {
            const float a0 = static_cast<float>(i) / steps * 6.2831853f;
            const float a1 = static_cast<float>(i + 1) / steps * 6.2831853f;
            thickLine(r,
                      128 + std::cos(a0) * 108.f, 128 + std::sin(a0) * 28.f,
                      128 + std::cos(a1) * 108.f, 128 + std::sin(a1) * 28.f,
                      14, ring);
        }
        fillCircle(r, 128, 128, 58, body);
        fillEllipse(r, 116, 112, 24, 10, rgb(246, 230, 186));
        for (int i = 0; i < steps / 2; ++i) {
            const float a0 = static_cast<float>(i) / steps * 6.2831853f;
            const float a1 = static_cast<float>(i + 1) / steps * 6.2831853f;
            thickLine(r,
                      128 + std::cos(a0) * 108.f, 128 + std::sin(a0) * 28.f,
                      128 + std::cos(a1) * 108.f, 128 + std::sin(a1) * 28.f,
                      14, ring);
        }
    }
}

void clearTransparent(SDL_Renderer* r, float x, float y, float w, float h) {
    if (w <= 0.f || h <= 0.f)
        return;
    SDL_BlendMode prev = SDL_BLENDMODE_BLEND;
    SDL_GetRenderDrawBlendMode(r, &prev);
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 0);
    SDL_FRect rect{x, y, w, h};
    SDL_RenderFillRectF(r, &rect);
    SDL_SetRenderDrawBlendMode(r, prev);
}

void clearOutsideCircle(SDL_Renderer* r, float cx, float cy, float rad) {
    for (int y = 0; y < static_cast<int>(S); ++y) {
        const float dy = static_cast<float>(y) + 0.5f - cy;
        if (dy * dy >= rad * rad) {
            clearTransparent(r, 0, static_cast<float>(y), S, 1);
            continue;
        }
        const float half = std::sqrt(rad * rad - dy * dy);
        clearTransparent(r, 0, static_cast<float>(y), cx - half, 1);
        clearTransparent(r, cx + half, static_cast<float>(y), S - (cx + half), 1);
    }
}

void clearOutsideConvex(SDL_Renderer* r, const SDL_FPoint* pts, int n) {
    for (int y = 0; y < static_cast<int>(S); ++y) {
        const float yy = static_cast<float>(y) + 0.5f;
        float minX = S;
        float maxX = 0;
        bool hit = false;
        for (int i = 0; i < n; ++i) {
            const SDL_FPoint a = pts[i];
            const SDL_FPoint b = pts[(i + 1) % n];
            if ((a.y > yy) == (b.y > yy))
                continue;
            const float t = (yy - a.y) / (b.y - a.y);
            const float x = a.x + t * (b.x - a.x);
            minX = std::min(minX, x);
            maxX = std::max(maxX, x);
            hit = true;
        }
        if (!hit) {
            clearTransparent(r, 0, static_cast<float>(y), S, 1);
            continue;
        }
        clearTransparent(r, 0, static_cast<float>(y), minX, 1);
        clearTransparent(r, maxX, static_cast<float>(y), S - maxX, 1);
    }
}

void trianglePoints(SDL_FPoint pts[3]) {
    // Center the bounding box in the 256×256 glyph (not the centroid — that sits too high).
    const float halfBase = 88.f;
    const float height = 176.f * 0.8660254f;
    const float top = (S - height) * 0.5f;
    pts[0] = {S * 0.5f, top};
    pts[1] = {S * 0.5f - halfBase, top + height};
    pts[2] = {S * 0.5f + halfBase, top + height};
}

void diamondPoints(SDL_FPoint pts[4]) {
    pts[0] = {128, 28};
    pts[1] = {228, 128};
    pts[2] = {128, 228};
    pts[3] = {28, 128};
}

void circles(SDL_Renderer* r, int symbol, bool highContrast, SDL_Color ink) {
    if (highContrast) {
        pattern(r, symbol, ink);
        clearOutsideCircle(r, 128, 128, 100);
    } else {
        fillCircle(r, 128, 128, 100, palette(symbol));
    }
}

void triangles(SDL_Renderer* r, int symbol, bool highContrast, SDL_Color ink) {
    SDL_FPoint pts[3];
    trianglePoints(pts);
    if (highContrast) {
        pattern(r, symbol, ink);
        clearOutsideConvex(r, pts, 3);
    } else {
        fillPoly(r, pts, 3, palette(symbol));
    }
}

void diamonds(SDL_Renderer* r, int symbol, bool highContrast, SDL_Color ink) {
    SDL_FPoint pts[4];
    diamondPoints(pts);
    if (highContrast) {
        pattern(r, symbol, ink);
        clearOutsideConvex(r, pts, 4);
    } else {
        fillPoly(r, pts, 4, palette(symbol));
    }
}

} // namespace

SDL_Color builtinSetInk(const std::string& setId) {
    return setAccent(setId);
}

void paintBuiltinGlyph(SDL_Renderer* renderer, const std::string& setId, int symbol, const GlyphStyle& style) {
    if (symbol < 1)
        symbol = 1;
    if (symbol > 6)
        symbol = 6;
    if (setId == "dice")
        dice(renderer, symbol, style.ink, style.dark);
    else if (setId == "roman")
        roman(renderer, symbol, setAccent(setId));
    else if (setId == "operators")
        operators(renderer, symbol, setAccent(setId));
    else if (setId == "colors") {
        if (style.highContrast)
            pattern(renderer, symbol, style.ink);
        else
            roundRect(renderer, 28, 28, 200, 200, 28, palette(symbol));
    } else if (setId == "circles")
        circles(renderer, symbol, style.highContrast, style.ink);
    else if (setId == "triangles")
        triangles(renderer, symbol, style.highContrast, style.ink);
    else if (setId == "diamonds")
        diamonds(renderer, symbol, style.highContrast, style.ink);
    else if (setId == "animals")
        animals(renderer, symbol, style.ink);
    else if (setId == "houses")
        houses(renderer, symbol);
    else if (setId == "flags")
        flags(renderer, symbol);
    else if (setId == "sports")
        sports(renderer, symbol, style.ink);
    else if (setId == "cards")
        cards(renderer, symbol);
    else if (setId == "ranks")
        ranks(renderer, symbol);
    else if (setId == "planets")
        planets(renderer, symbol);
}

const char* builtinSetName(const std::string& setId) {
    if (setId == "digits") return "Digits";
    if (setId == "letters") return "Letters";
    if (setId == "roman") return "Roman";
    if (setId == "dice") return "Dice";
    if (setId == "colors") return "Colors";
    if (setId == "circles") return "Circles";
    if (setId == "triangles") return "Triangles";
    if (setId == "diamonds") return "Diamonds";
    if (setId == "operators") return "Operators";
    if (setId == "animals") return "Animals";
    if (setId == "houses") return "Houses";
    if (setId == "flags") return "Flags";
    if (setId == "sports") return "Sports";
    if (setId == "cards") return "Cards";
    if (setId == "ranks") return "Ranks";
    if (setId == "planets") return "Planets";
    return nullptr;
}

bool isBuiltinSet(const std::string& setId) {
    return builtinSetName(setId) != nullptr;
}
