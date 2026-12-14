// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "app.hpp"

#include "glyphs.hpp"
#include "platform.hpp"

#include "../logic/engine.hpp"

#include <SDL.h>
#include <SDL_ttf.h>
#include <SDL_syswm.h>

#include "stb_image.h"

#include <objbase.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

namespace {

std::string readFileFont();

enum class Sfx { Click, Place, Exclude, Win, Lose };

struct SfxClip {
    Uint8* data = nullptr;
    Uint32 len = 0;
    bool fromWav = false;
};

struct SfxVoice {
    const Uint8* data = nullptr;
    Uint32 len = 0;
    Uint32 pos = 0;
};

struct SfxPlayer {
    SDL_AudioDeviceID device = 0;
    SDL_AudioSpec spec{};
    SfxClip clips[5]{};
    SfxVoice voices[8]{};
    std::atomic<int> volume{20};
};

SfxPlayer sfx;

void sfxCallback(void* userdata, Uint8* stream, int length) {
    auto* player = static_cast<SfxPlayer*>(userdata);
    std::memset(stream, 0, static_cast<size_t>(length));
    const int gain = std::clamp(player->volume.load(), 0, 100) * SDL_MIX_MAXVOLUME / 100;
    if (gain <= 0)
        return;
    for (auto& voice : player->voices) {
        if (!voice.data || voice.pos >= voice.len)
            continue;
        const Uint32 take = std::min<Uint32>(voice.len - voice.pos, static_cast<Uint32>(length));
        SDL_MixAudioFormat(stream, voice.data + voice.pos, player->spec.format, take, gain);
        voice.pos += take;
        if (voice.pos >= voice.len)
            voice.data = nullptr;
    }
}

void sfxSetVolume(int volume) {
    sfx.volume.store(std::clamp(volume, 0, 100));
}

bool sfxLoadResource(Sfx id) {
    const int resourceId = 3 + static_cast<int>(id);
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(resourceId), MAKEINTRESOURCEW(10));
    if (!resource)
        return false;
    HGLOBAL loaded = LoadResource(nullptr, resource);
    const DWORD size = SizeofResource(nullptr, resource);
    void* bytes = LockResource(loaded);
    if (!bytes || size < 44)
        return false;
    SDL_RWops* rw = SDL_RWFromConstMem(bytes, static_cast<int>(size));
    SDL_AudioSpec file{};
    Uint8* data = nullptr;
    Uint32 length = 0;
    if (!SDL_LoadWAV_RW(rw, 1, &file, &data, &length))
        return false;
    SfxClip& clip = sfx.clips[static_cast<int>(id)];
    if (file.format == sfx.spec.format && file.channels == sfx.spec.channels && file.freq == sfx.spec.freq) {
        clip.data = data;
        clip.len = length;
        clip.fromWav = true;
        return true;
    }
    SDL_AudioCVT convert;
    if (SDL_BuildAudioCVT(&convert, file.format, file.channels, file.freq,
                          sfx.spec.format, sfx.spec.channels, sfx.spec.freq) < 0) {
        SDL_FreeWAV(data);
        return false;
    }
    convert.len = static_cast<int>(length);
    convert.buf = static_cast<Uint8*>(SDL_malloc(static_cast<size_t>(convert.len) * static_cast<size_t>(convert.len_mult)));
    if (!convert.buf) {
        SDL_FreeWAV(data);
        return false;
    }
    std::memcpy(convert.buf, data, length);
    SDL_FreeWAV(data);
    if (SDL_ConvertAudio(&convert) < 0) {
        SDL_free(convert.buf);
        return false;
    }
    clip.data = convert.buf;
    clip.len = static_cast<Uint32>(convert.len_cvt);
    clip.fromWav = false;
    return true;
}

void sfxStart(int volume) {
    sfxSetVolume(volume);
    SDL_AudioSpec want{};
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = sfxCallback;
    want.userdata = &sfx;
    sfx.device = SDL_OpenAudioDevice(nullptr, 0, &want, &sfx.spec, 0);
    if (!sfx.device)
        return;
    for (int i = 0; i < 5; ++i)
        sfxLoadResource(static_cast<Sfx>(i));
    SDL_PauseAudioDevice(sfx.device, 0);
}

void sfxStop() {
    if (sfx.device) {
        SDL_CloseAudioDevice(sfx.device);
        sfx.device = 0;
    }
    for (auto& clip : sfx.clips) {
        if (!clip.data)
            continue;
        if (clip.fromWav)
            SDL_FreeWAV(clip.data);
        else
            SDL_free(clip.data);
        clip = {};
    }
}

void playSfx(Sfx id) {
    if (!sfx.device || sfx.volume.load() <= 0)
        return;
    const int index = static_cast<int>(id);
    if (index < 0 || index >= 5 || !sfx.clips[index].data)
        return;
    SDL_LockAudioDevice(sfx.device);
    SfxVoice* slot = nullptr;
    for (auto& voice : sfx.voices) {
        if (!voice.data) {
            slot = &voice;
            break;
        }
    }
    if (!slot)
        slot = &sfx.voices[0];
    slot->data = sfx.clips[index].data;
    slot->len = sfx.clips[index].len;
    slot->pos = 0;
    SDL_UnlockAudioDevice(sfx.device);
}

enum class Modal {
    None, Pause, Lose, Win, Scores, Rules, About, Options, Load, SaveChoice, SaveName, Name, Message, PickSet
};

struct Palette {
    SDL_Color window, tile, ink, border, button, buttonInk, title, muted, accent, bad, good, overlay, slot;
};

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

struct Layout {
    float tile = 48;
    float gap = 4;
    Rect board, horiz, vert, title, timer, undo;
    Rect buttons[7];
    int buttonCount = 6;
    bool undoOn = false;
};

const char* kDefaults[6] = {"digits", "letters", "roman", "dice", "colors", "operators"};

enum class RuleSample { None, Under, Near, LeftOf, Between };

struct RuleBlock {
    const char* text;
    RuleSample sample;
};

const RuleBlock kRuleBlocks[] = {
    {"Open every card on the 6 by 6 board. Each row is one set of six symbols, and each symbol appears once in that row. Columns are groups: the hints say which symbols share a column, or how those columns sit next to each other.", RuleSample::None},
    {"A closed cell shows every symbol that might still belong there, drawn small. Left-click a small picture to place it. Right-click a small picture to rule it out.", RuleSample::None},
    {"Hints under the board are pairs. Those two symbols are in the same column.", RuleSample::Under},
    {"Hints to the right of the board show how those columns sit next to each other. A mark between two pictures is not a symbol from any set.", RuleSample::None},
    {"A red double arrow means the two symbols are neighbours. Either one may be on the left.", RuleSample::Near},
    {"Three red dots mean the picture on the left is somewhere to the left of the picture on the right. They may be next to each other, or far apart.", RuleSample::LeftOf},
    {"Three pictures in a row, with nothing between them, mean the middle symbol sits between the other two, in neighbouring columns. The outer pair may be swapped.", RuleSample::Between},
    {"Right-click a hint to set it aside. The other hints stay where they are. Switch shows the hints you set aside, still in those places. Right-click one of them to bring it back.", RuleSample::None},
    {"The clock records your time. A win can enter the hall of fame unless you restarted, loaded a save, or used undo.", RuleSample::None},
};
constexpr int kRuleCount = static_cast<int>(sizeof(kRuleBlocks) / sizeof(kRuleBlocks[0]));
constexpr int kScoreSlots = 20;
constexpr float kScoreRow = 28.f;

struct GlyphKey {
    std::string set;
    int symbol = 1;
    bool dark = false;
    bool contrast = false;
    bool operator<(const GlyphKey& o) const {
        if (set != o.set) return set < o.set;
        if (symbol != o.symbol) return symbol < o.symbol;
        if (dark != o.dark) return dark < o.dark;
        return contrast < o.contrast;
    }
};

struct TextKey {
    std::string text;
    int size = 16;
    Uint32 color = 0;
    bool operator<(const TextKey& o) const {
        if (text != o.text) return text < o.text;
        if (size != o.size) return size < o.size;
        return color < o.color;
    }
};

struct MenuGeom {
    float titleSize = 48;
    float lineSize = 18;
    float bw = 360;
    float bh = 48;
    float gap = 12;
    float x = 0;
    float titleY = 0;
    float buttonsY = 0;
};

MenuGeom menuGeom(int rw, int rh) {
    const float scale = std::clamp(std::min(rw / 1280.f, rh / 800.f), 0.72f, 2.2f);
    MenuGeom g;
    g.titleSize = 54.f * scale;
    g.lineSize = 20.f * scale;
    g.bw = 460.f * scale;
    g.bh = 58.f * scale;
    g.gap = 14.f * scale;
    g.x = (rw - g.bw) * 0.5f;
    g.titleY = rh * 0.055f;
    g.buttonsY = g.titleY + g.titleSize + 16.f * scale + 3.f * (g.lineSize + 8.f * scale) + 16.f * scale;
    const float bottom = g.buttonsY + 7.f * g.bh + 6.f * g.gap;
    const float limit = rh * 0.97f;
    if (bottom > limit) {
        const float fit = (limit - g.buttonsY) / (7.f * g.bh + 6.f * g.gap);
        if (fit > 0.15f && fit < 1.f) {
            g.bh *= fit;
            g.gap *= fit;
        }
    }
    return g;
}

Rect panelFor(Modal modal, int rw, int rh) {
    const float W = static_cast<float>(rw);
    const float H = static_cast<float>(rh);
    const float scale = std::clamp(std::min(W / 1280.f, H / 800.f), 0.82f, 1.65f);
    auto centered = [&](float w, float h) {
        return Rect{(W - w) * 0.5f, (H - h) * 0.5f, w, h};
    };
    switch (modal) {
    case Modal::Pause:
    case Modal::Message:
        return Rect{W * 0.25f, H * 0.38f, W * 0.5f, H * 0.22f};
    case Modal::Lose:
        return centered(640.f * scale, 168.f * scale);
    case Modal::Win:
        return centered(720.f * scale, 168.f * scale);
    case Modal::SaveChoice:
        return centered(520.f * scale, 280.f * scale);
    case Modal::Name:
    case Modal::SaveName:
        return centered(560.f * scale, 230.f * scale);
    default:
        return Rect{W * 0.18f, H * 0.12f, W * 0.64f, H * 0.76f};
    }
}

void loseButtons(const Rect& panel, Rect& a, Rect& b, Rect& c) {
    const float bh = std::clamp(panel.h * 0.28f, 36.f, 52.f);
    const float bw = (panel.w - 40.f) / 3.f;
    const float by = panel.y + panel.h - bh - 16.f;
    a = {panel.x + 12.f, by, bw, bh};
    b = {panel.x + 16.f + bw, by, bw, bh};
    c = {panel.x + 20.f + 2.f * bw, by, bw, bh};
}

Rect nameField(const Rect& panel) {
    const float h = std::clamp(panel.h * 0.22f, 36.f, 52.f);
    return {panel.x + 24.f, panel.y + panel.h * 0.36f, panel.w - 48.f, h};
}

Rect nameOk(const Rect& panel) {
    const float h = std::clamp(panel.h * 0.18f, 36.f, 48.f);
    return {panel.x + panel.w * 0.30f, panel.y + panel.h - h - 16.f, panel.w * 0.40f, h};
}

Rect choiceButton(const Rect& panel, int index) {
    const float h = std::clamp(panel.h * 0.16f, 40.f, 64.f);
    const float y = panel.y + panel.h * (0.28f + index * 0.22f);
    return {panel.x + panel.w * 0.12f, y, panel.w * 0.76f, h};
}

int dialogTitle(const Rect& panel) {
    return static_cast<int>(std::clamp(panel.h * 0.05f, 28.f, 46.f));
}

int dialogBody(const Rect& panel) {
    return static_cast<int>(std::clamp(panel.h * 0.034f, 20.f, 32.f));
}

float listRowH(float panelH) {
    return std::clamp(panelH * 0.055f, 38.f, 54.f);
}

float scoresMaxScroll(float panelH) {
    const float row = listRowH(panelH);
    const float view = std::max(0.f, panelH - std::clamp(panelH * 0.16f, 120.f, 170.f));
    return std::max(0.f, kScoreSlots * row - view);
}

float loadMaxScroll(float panelH, int count) {
    const float row = listRowH(panelH);
    const float title = std::clamp(panelH * 0.05f, 28.f, 46.f);
    const float header = panelH * 0.02f + title + 18.f;
    const float footer = row * 2.4f + 16.f;
    const float view = std::max(0.f, panelH - header - footer);
    return std::max(0.f, count * row - view);
}

struct OptionsGeom {
    int title = 28;
    int body = 20;
    int note = 18;
    float displayLabelY = 0;
    float volumeLabelY = 0;
    Rect light, dark, follow, contrast, mistake, full, volume, volumeHit;
    Rect rows[6];
    Rect importFolder, importZip, close;
};

OptionsGeom optionsGeom(const Rect& panel) {
    OptionsGeom g;
    g.title = dialogTitle(panel);
    g.body = dialogBody(panel);
    g.note = std::max(16, g.body - 2);
    const float pad = std::max(18.f, panel.w * 0.03f);
    const float gap = std::max(8.f, panel.h * 0.014f);
    const float btnH = std::clamp(panel.h * 0.068f, 42.f, 64.f);
    const float bottom = std::clamp(panel.h * 0.07f, 44.f, 60.f);
    float y = std::max(10.f, panel.h * 0.012f);
    y += static_cast<float>(g.title) + gap * 0.5f;
    g.displayLabelY = y;
    y += static_cast<float>(g.body) + gap;
    const float inner = panel.w - pad * 2.f;
    const float w1 = inner * 0.22f;
    const float w2 = inner * 0.2f;
    const float w3 = inner - w1 - w2 - gap * 2.f;
    g.light = {panel.x + pad, panel.y + y, w1, btnH};
    g.dark = {g.light.x + w1 + gap, panel.y + y, w2, btnH};
    g.follow = {g.dark.x + w2 + gap, panel.y + y, std::max(40.f, w3), btnH};
    y += btnH + gap;
    const float half = (inner - gap) * 0.5f;
    g.contrast = {panel.x + pad, panel.y + y, half, btnH};
    g.mistake = {g.contrast.x + half + gap, panel.y + y, half, btnH};
    y += btnH + gap;
    g.full = {panel.x + pad, panel.y + y, half * 1.15f, btnH};
    y += btnH + gap;
    g.volumeLabelY = y;
    y += static_cast<float>(g.note) + gap * 0.45f;
    g.volume = {panel.x + pad, panel.y + y, inner, std::max(12.f, btnH * 0.24f)};
    g.volumeHit = {g.volume.x, g.volume.y - 8.f, g.volume.w, g.volume.h + 16.f};
    y += g.volume.h + gap * 1.85f;
    const float footerGap = std::max(14.f, gap * 1.6f);
    const float rowsBottom = panel.h - bottom - footerGap - gap;
    const float avail = std::max(btnH, rowsBottom - y);
    const float rowH = std::min(btnH * 1.15f, (avail - gap * 5.f) / 6.f);
    for (int i = 0; i < 6; ++i) {
        g.rows[i] = {panel.x + pad, panel.y + y, inner, std::max(36.f, rowH)};
        y += g.rows[i].h + gap;
    }
    const float by = panel.y + panel.h - bottom - footerGap;
    g.importFolder = {panel.x + pad, by, bottom * 2.7f, bottom};
    g.importZip = {g.importFolder.x + g.importFolder.w + gap, by, bottom * 2.3f, bottom};
    g.close = {g.importZip.x + g.importZip.w + gap, by, bottom * 2.1f, bottom};
    return g;
}

struct PickerMetrics {
    float top = 52;
    float row = 64;
    float stride = 72;
    float icon = 44;
    float footer = 68;
    int label = 20;
};

PickerMetrics pickerMetrics(float panelH) {
    PickerMetrics m;
    m.top = std::clamp(panelH * 0.08f, 52.f, 72.f);
    m.row = std::clamp(panelH * 0.09f, 60.f, 88.f);
    m.stride = m.row + std::max(8.f, panelH * 0.012f);
    m.icon = m.row * 0.7f;
    m.footer = std::clamp(panelH * 0.1f, 64.f, 84.f);
    m.label = static_cast<int>(std::clamp(m.row * 0.32f, 18.f, 30.f));
    return m;
}

int pickerChoiceCount() {
    return 16 + static_cast<int>(listImportedSets().size());
}

float pickerMaxScroll(float panelH) {
    const PickerMetrics m = pickerMetrics(panelH);
    const float view = std::max(0.f, panelH - m.top - m.footer);
    return std::max(0.f, pickerChoiceCount() * m.stride - view);
}

std::vector<std::string> wrapText(TTF_Font* font, const std::string& paragraph, int maxWidth) {
    std::vector<std::string> lines;
    if (!font || paragraph.empty() || maxWidth < 20)
        return lines;
    std::istringstream words(paragraph);
    std::string word;
    std::string line;
    while (words >> word) {
        const std::string trial = line.empty() ? word : line + " " + word;
        int width = 0;
        int height = 0;
        TTF_SizeUTF8(font, trial.c_str(), &width, &height);
        if (width > maxWidth && !line.empty()) {
            lines.push_back(line);
            line = word;
        } else
            line = trial;
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

void fillDisk(SDL_Renderer* renderer, float cx, float cy, float rad, SDL_Color color) {
    constexpr int N = 18;
    SDL_Vertex verts[N];
    int idx[(N - 2) * 3];
    for (int i = 0; i < N; ++i) {
        const float a = static_cast<float>(i) / N * 6.2831853f;
        verts[i].position = SDL_FPoint{cx + std::cos(a) * rad, cy + std::sin(a) * rad};
        verts[i].color = color;
        verts[i].tex_coord = SDL_FPoint{0, 0};
    }
    int n = 0;
    for (int i = 1; i < N - 1; ++i) {
        idx[n++] = 0;
        idx[n++] = i;
        idx[n++] = i + 1;
    }
    SDL_RenderGeometry(renderer, nullptr, verts, N, idx, n);
}

void fillTri(SDL_Renderer* renderer, SDL_FPoint a, SDL_FPoint b, SDL_FPoint c, SDL_Color color) {
    SDL_Vertex verts[3];
    SDL_FPoint pts[3] = {a, b, c};
    for (int i = 0; i < 3; ++i) {
        verts[i].position = pts[i];
        verts[i].color = color;
        verts[i].tex_coord = SDL_FPoint{0, 0};
    }
    SDL_RenderGeometry(renderer, nullptr, verts, 3, nullptr, 0);
}

void doubleArrow(SDL_Renderer* renderer, float x, float cy, float w, float h, SDL_Color color) {
    const float head = h;
    const float shaftH = std::max(4.f, h * 0.34f);
    SDL_FRect shaft{x + head * 0.55f, cy - shaftH * 0.5f, std::max(1.f, w - head * 1.1f), shaftH};
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, 255);
    SDL_RenderFillRectF(renderer, &shaft);
    fillTri(renderer, {x, cy}, {x + head, cy - h * 0.5f}, {x + head, cy + h * 0.5f}, color);
    fillTri(renderer, {x + w, cy}, {x + w - head, cy - h * 0.5f}, {x + w - head, cy + h * 0.5f}, color);
}

void setWindowIcon(SDL_Window* window) {
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(10));
    if (!resource)
        return;
    HGLOBAL loaded = LoadResource(nullptr, resource);
    const DWORD size = SizeofResource(nullptr, resource);
    void* bytes = LockResource(loaded);
    if (!bytes || size < 32)
        return;
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes), static_cast<int>(size), &width, &height, &channels, 4);
    if (!pixels)
        return;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, width, height, 32, width * 4, SDL_PIXELFORMAT_RGBA32);
    if (surface) {
        SDL_SetWindowIcon(window, surface);
        SDL_FreeSurface(surface);
    }
    stbi_image_free(pixels);
}

std::string clockText(int ms) {
    int seconds = std::max(0, ms) / 1000;
    const int h = seconds / 3600;
    seconds %= 3600;
    const int m = seconds / 60;
    seconds %= 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", h, m, seconds);
    return buf;
}

bool knownSet(const std::string& id) {
    return isBuiltinSet(id) || importedSetExists(id);
}

std::string setLabel(const std::string& id) {
    if (const char* name = builtinSetName(id))
        return name;
    for (const auto& set : listImportedSets())
        if (set.id == id)
            return set.name;
    return id;
}

class App {
public:
    int run();

private:
    bool init();
    void shutdown();
    void loop();
    void onEvent(const SDL_Event& event);
    void tick();
    void draw();
    void layoutFor(int width, int height);
    void ensureGlyphs();
    SDL_Texture* glyph(const std::string& set, int symbol);
    SDL_Texture* text(const std::string& value, int size, SDL_Color color);
    TTF_Font* fontAt(int px);
    void drawText(const std::string& value, int size, SDL_Color color, float x, float y, float w, float h, bool center);
    void drawTextOutlined(const std::string& value, int size, SDL_Color color, float x, float y, float w, float h, bool center);
    void fill(const Rect& r, SDL_Color c);
    void stroke(const Rect& r, SDL_Color c, int thick);
    void button(const Rect& r, const std::string& label, bool enabled, float fontScale = 0.42f);
    void presentBoard();
    void presentHints();
    void presentChrome();
    void presentWelcome(int width, int height);
    void presentModal();
    void click(float x, float y, int button);
    void clickBoard(float x, float y, int button);
    void clickHints(float x, float y, int button);
    void afterMove(bool changed);
    void pushUndo();
    void doUndo();
    void startNew();
    void tryAgain();
    void openWin();
    void commitName();
    void commitSave();
    void loadSelected();
    void adoptLoaded(const std::string loaded[6], const std::string& note);
    void importSaveFile();
    void saveToFile();
    void applyDisplayNow();
    void rememberWindow();
    void toggleFullscreen();
    bool darkNow() const;
    Palette colors() const;
    void toPixel(int x, int y, float& px, float& py) const;
    void message(const std::string& text);
    void clearGlyphs();
    SDL_Texture* makeGlyph(const std::string& set, int symbol);
    void loadBackground();
    void presentBackground(int width, int height);
    static void clampWindowPlacement(int& x, int& y, int& w, int& h);

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    SDL_RWops* fontRw_ = nullptr;
    std::vector<unsigned char> fontBytes_;
    std::map<int, TTF_Font*> fonts_;
    std::map<GlyphKey, SDL_Texture*> glyphs_;
    std::map<TextKey, SDL_Texture*> texts_;
    SDL_Texture* background_ = nullptr;
    int backgroundW_ = 0;
    int backgroundH_ = 0;
    Settings settings_;
    PuzzleLogic logic_;
    std::string sets_[6];
    std::vector<LogicSnapshot> undo_;
    bool playing_ = false;
    Modal modal_ = Modal::None;
    Modal under_ = Modal::None;
    std::string typing_;
    std::string message_;
    std::vector<ScoreEntry> scores_;
    int scoreHighlight_ = -1;
    float scoresScroll_ = 0;
    std::vector<SaveInfo> saves_;
    int saveIndex_ = 0;
    float loadScroll_ = 0;
    int pickRow_ = 0;
    float rulesScroll_ = 0;
    float rulesContent_ = 0;
    float rulesListTop_ = 0;
    float rulesListH_ = 0;
    Rect rulesTrack_{};
    Rect rulesThumb_{};
    bool dragRulesScroll_ = false;
    float dragRulesOffset_ = 0;
    float pickerScroll_ = 0;
    bool dragVolume_ = false;
    bool awaitingUndo_ = false;
    Layout layout_{};
    float mouseX_ = -1;
    float mouseY_ = -1;
    Uint32 lastTick_ = 0;
    int hoverCol_ = -1, hoverRow_ = -1, hoverSub_ = -1;
    int hoverHoriz_ = -1, hoverVert_ = -1;
    bool quit_ = false;
};

bool setUsesHighContrastPatterns(const std::string& set) {
    return set == "colors" || set == "circles" || set == "triangles" || set == "diamonds";
}

Palette App::colors() const {
    Palette p{};
    if (!darkNow()) {
        p.window = {243, 240, 232, 255};
        p.tile = {255, 255, 255, 255};
        p.ink = {26, 26, 26, 255};
        p.border = {186, 180, 168, 255};
        p.button = {232, 226, 214, 255};
        p.buttonInk = {26, 26, 26, 255};
        p.title = {32, 32, 32, 255};
        p.muted = {110, 104, 96, 255};
        p.accent = {36, 92, 168, 255};
        p.bad = {176, 48, 40, 255};
        p.good = {24, 120, 72, 255};
        p.overlay = {20, 16, 12, 150};
        p.slot = {236, 232, 224, 255};
    } else {
        p.window = {44, 44, 46, 255};
        p.tile = {62, 62, 66, 255};
        p.ink = {242, 242, 242, 255};
        p.border = {96, 96, 102, 255};
        p.button = {72, 72, 78, 255};
        p.buttonInk = {242, 242, 242, 255};
        p.title = {244, 244, 244, 255};
        p.muted = {168, 168, 172, 255};
        p.accent = {120, 176, 255, 255};
        p.bad = {255, 120, 108, 255};
        p.good = {120, 220, 160, 255};
        p.overlay = {0, 0, 0, 160};
        p.slot = {52, 52, 56, 255};
    }
    return p;
}

bool App::darkNow() const {
    if (settings_.display == DisplayMode::Dark)
        return true;
    if (settings_.display == DisplayMode::Light)
        return false;
    return !systemUsesLightTheme();
}

void App::toPixel(int x, int y, float& px, float& py) const {
    int ww = 1, wh = 1, rw = 1, rh = 1;
    SDL_GetWindowSize(window_, &ww, &wh);
    SDL_GetRendererOutputSize(renderer_, &rw, &rh);
    px = x * (rw / static_cast<float>(std::max(ww, 1)));
    py = y * (rh / static_cast<float>(std::max(wh, 1)));
}

TTF_Font* App::fontAt(int px) {
    px = std::clamp(px, 10, 220);
    if (auto it = fonts_.find(px); it != fonts_.end())
        return it->second;
    SDL_RWops* rw = SDL_RWFromConstMem(fontBytes_.data(), static_cast<int>(fontBytes_.size()));
    TTF_Font* font = TTF_OpenFontRW(rw, 1, px);
    fonts_[px] = font;
    return font;
}

SDL_Texture* App::text(const std::string& value, int size, SDL_Color color) {
    if (value.empty())
        return nullptr;
    TextKey key{value, size, (static_cast<Uint32>(color.r) << 16) | (static_cast<Uint32>(color.g) << 8) | color.b};
    if (auto it = texts_.find(key); it != texts_.end())
        return it->second;
    TTF_Font* font = fontAt(size);
    if (!font)
        return nullptr;
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, value.c_str(), color);
    if (!surface)
        return nullptr;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer_, surface);
    SDL_FreeSurface(surface);
    if (texture)
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    texts_[key] = texture;
    return texture;
}

void App::drawText(const std::string& value, int size, SDL_Color color, float x, float y, float w, float h, bool center) {
    SDL_Texture* texture = text(value, size, color);
    if (!texture)
        return;
    int tw = 0, th = 0;
    SDL_QueryTexture(texture, nullptr, nullptr, &tw, &th);
    SDL_FRect dest{x, y + (h - th) * 0.5f, static_cast<float>(tw), static_cast<float>(th)};
    if (center)
        dest.x = x + (w - tw) * 0.5f;
    if (dest.w > w && w > 0) {
        dest.w = w;
        dest.h = th * (w / static_cast<float>(tw));
        dest.y = y + (h - dest.h) * 0.5f;
        if (center)
            dest.x = x;
    }
    SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
}

void App::drawTextOutlined(const std::string& value, int size, SDL_Color color, float x, float y, float w, float h, bool center) {
    const SDL_Color shadow{0, 0, 0, 255};
    const float o = std::max(1.5f, size * 0.06f);
    const float ox[] = {-o, o, 0, 0, -o, o, -o, o};
    const float oy[] = {0, 0, -o, o, -o, -o, o, o};
    for (int i = 0; i < 8; ++i)
        drawText(value, size, shadow, x + ox[i], y + oy[i], w, h, center);
    drawText(value, size, color, x, y, w, h, center);
}

void App::fill(const Rect& r, SDL_Color c) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a);
    SDL_FRect fr{r.x, r.y, r.w, r.h};
    SDL_RenderFillRectF(renderer_, &fr);
}

void App::stroke(const Rect& r, SDL_Color c, int thick) {
    SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, 255);
    for (int i = 0; i < thick; ++i) {
        SDL_FRect fr{r.x + i, r.y + i, r.w - 2.f * i, r.h - 2.f * i};
        SDL_RenderDrawRectF(renderer_, &fr);
    }
}

void App::clearGlyphs() {
    for (auto& [_, texture] : glyphs_)
        SDL_DestroyTexture(texture);
    glyphs_.clear();
}

SDL_Texture* App::makeGlyph(const std::string& set, int symbol) {
    const bool user = set.rfind("user:", 0) == 0;
    if (user) {
        const std::wstring path = importedPngPath(set, symbol);
        int w = 0, h = 0, n = 0;
        stbi_uc* pixels = stbi_load(wideToUtf8(path).c_str(), &w, &h, &n, 4);
        if (!pixels)
            return nullptr;
        SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(
            pixels, w, h, 32, w * 4, SDL_PIXELFORMAT_RGBA32);
        SDL_Texture* texture = surface ? SDL_CreateTextureFromSurface(renderer_, surface) : nullptr;
        if (surface)
            SDL_FreeSurface(surface);
        stbi_image_free(pixels);
        if (texture)
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        return texture;
    }

    SDL_Texture* texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 256, 256);
    if (!texture)
        return nullptr;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetRenderTarget(renderer_, texture);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 0);
    SDL_RenderClear(renderer_);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    GlyphStyle style;
    style.dark = darkNow();
    style.highContrast = settings_.highContrast;
    style.ink = colors().ink;
    if (set == "digits" || set == "letters" || set == "cards") {
        const char* cardRanks[] = {"9", "10", "J", "Q", "K", "A"};
        const int cardIndex = std::clamp(symbol, 1, 6) - 1;
        const std::string label = set == "digits" ? std::to_string(symbol)
            : set == "cards" ? cardRanks[cardIndex]
            : std::string(1, static_cast<char>('A' + symbol - 1));
        if (set == "cards")
            paintBuiltinGlyph(renderer_, set, symbol, style);
        const bool card = set == "cards";
        TTF_Font* font = fontAt(card ? (symbol == 2 ? 132 : 168) : 168);
        const SDL_Color cardInk{28, 24, 22, 255};
        const SDL_Color textInk = card ? cardInk : builtinSetInk(set);
        if (font) {
            SDL_Surface* surface = TTF_RenderUTF8_Blended(font, label.c_str(), textInk);
            if (surface) {
                SDL_SetRenderTarget(renderer_, nullptr);
                SDL_Texture* letter = SDL_CreateTextureFromSurface(renderer_, surface);
                SDL_SetRenderTarget(renderer_, texture);
                float dw = static_cast<float>(surface->w);
                float dh = static_cast<float>(surface->h);
                if (card) {
                    const float maxW = symbol == 2 ? 168.f : 132.f;
                    const float maxH = 132.f;
                    const float fit = std::min(1.f, std::min(maxW / dw, maxH / dh));
                    dw *= fit;
                    dh *= fit;
                }
                const float dx = card ? 128.f - dw * 0.5f : (256.f - dw) * 0.5f;
                const float dy = card ? 22.f : (256.f - dh) * 0.5f;
                SDL_FRect dest{dx, dy, dw, dh};
                if (letter) {
                    SDL_RenderCopyF(renderer_, letter, nullptr, &dest);
                    SDL_DestroyTexture(letter);
                }
                SDL_FreeSurface(surface);
            }
        }
    } else {
        paintBuiltinGlyph(renderer_, set, symbol, style);
    }
    SDL_SetRenderTarget(renderer_, nullptr);
    return texture;
}

SDL_Texture* App::glyph(const std::string& set, int symbol) {
    GlyphKey key{set, symbol, darkNow(), settings_.highContrast && setUsesHighContrastPatterns(set)};
    if (set.rfind("user:", 0) == 0)
        key.dark = false, key.contrast = false;
    if (auto it = glyphs_.find(key); it != glyphs_.end())
        return it->second;
    SDL_Texture* texture = makeGlyph(set, symbol);
    if (texture)
        glyphs_[key] = texture;
    return texture;
}

void App::layoutFor(int width, int height) {
    const float gapR = 0.09f;
    const float marginR = 0.28f;
    const float titleR = 0.72f;
    const float boardR = 6.f + 5.f * gapR;
    const float hintW = 3.f * (3.f + 2.f * 0.02f) + 2.f * gapR;
    const float hintH = 8.f + 7.f * gapR;
    const float btnR = 0.46f;
    const float leftH = boardR + 0.22f + 2.f * btnR + gapR;
    const float midH = std::max(leftH, hintH);
    const float vertR = 2.f + gapR;
    const float playW = boardR + 0.28f + hintW;
    const float vertSpan = 15.f + 14.f * gapR;
    const float innerW = std::max(playW, vertSpan);
    const float unitsW = marginR * 2.f + innerW;
    const float unitsH = marginR * 2.f + titleR + 0.16f + midH + 0.22f + vertR;
    const float tile = std::min(width / unitsW, height / unitsH);
    layout_.tile = tile;
    layout_.gap = tile * gapR;
    const float ox = (width - unitsW * tile) * 0.5f + marginR * tile;
    const float oy = (height - unitsH * tile) * 0.5f + marginR * tile;
    // Keep the board + side-hints block centered so left and right margins match.
    const float playOffset = (innerW - playW) * 0.5f * tile;
    const float playLeft = ox + playOffset;
    const float playRight = playLeft + playW * tile;
    layout_.title = {playLeft, oy, playW * tile * 0.58f, titleR * tile};
    layout_.timer = {playLeft + playW * tile * 0.62f, oy, playRight - (playLeft + playW * tile * 0.62f), titleR * tile};
    const float top = oy + (titleR + 0.16f) * tile;
    layout_.board = {playLeft, top, boardR * tile, boardR * tile};
    layout_.horiz = {playLeft + (boardR + 0.28f) * tile, top, hintW * tile, hintH * tile};
    const float btnTop = layout_.board.y + layout_.board.h + 0.22f * tile;
    const float btnH = btnR * tile;
    const int cols = layout_.undoOn ? 4 : 3;
    layout_.buttonCount = layout_.undoOn ? 7 : 6;
    for (int i = 0; i < layout_.buttonCount; ++i) {
        const int col = layout_.undoOn ? (i < 4 ? i : i - 4) : i % 3;
        const int row = layout_.undoOn ? (i < 4 ? 0 : 1) : i / 3;
        const int usedCols = (layout_.undoOn && row == 1) ? 3 : cols;
        const float w = (layout_.board.w - layout_.gap * (usedCols - 1)) / usedCols;
        layout_.buttons[i] = {layout_.board.x + col * (w + layout_.gap), btnTop + row * (btnH + layout_.gap), w, btnH};
    }
    const float vertTop = top + midH * tile + 0.22f * tile;
    const float vertW = std::min(vertSpan * tile, innerW * tile);
    layout_.vert = {ox + (innerW * tile - vertW) * 0.5f, vertTop, vertW, (2.f + gapR) * tile};
}

void App::ensureGlyphs() {}

void App::button(const Rect& r, const std::string& label, bool enabled, float fontScale) {
    const Palette pal = colors();
    fill(r, enabled ? pal.button : pal.slot);
    stroke(r, enabled ? pal.border : pal.muted, 2);
    const float scale = std::clamp(fontScale, 0.3f, 0.7f);
    drawText(label, static_cast<int>(r.h * scale), enabled ? pal.buttonInk : pal.muted, r.x, r.y, r.w, r.h, true);
}

void App::presentBoard() {
    const Palette pal = colors();
    const float tile = (layout_.board.w - 5.f * layout_.gap) / 6.f;
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 6; ++col) {
            Rect cell{
                layout_.board.x + col * (tile + layout_.gap),
                layout_.board.y + row * (tile + layout_.gap),
                tile, tile};
            fill(cell, pal.tile);
            const bool hot = hoverCol_ == col && hoverRow_ == row;
            if (logic_.possibilities().isDefined(col, row)) {
                const int symbol = logic_.possibilities().getDefined(col, row);
                if (SDL_Texture* texture = glyph(sets_[row], symbol)) {
                    const float inset = tile * 0.08f;
                    SDL_FRect dest{cell.x + inset, cell.y + inset, cell.w - 2 * inset, cell.h - 2 * inset};
                    SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
                }
            } else {
                const float mini = tile / 3.f;
                const float top = cell.y + tile / 6.f;
                for (int i = 0; i < 6; ++i) {
                    if (!logic_.possibilities().isPossible(col, row, i + 1))
                        continue;
                    const int c = i % 3;
                    const int r = i / 3;
                    SDL_FRect dest{cell.x + c * mini, top + r * mini, mini, mini};
                    if (SDL_Texture* texture = glyph(sets_[row], i + 1))
                        SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
                    if (hot && hoverSub_ == i + 1)
                        stroke(Rect{dest.x, dest.y, dest.w, dest.h}, pal.accent, 2);
                }
            }
            stroke(cell, hot ? pal.accent : pal.border, hot ? 3 : 2);
        }
    }
}

void App::presentHints() {
    const Palette pal = colors();
    const float tile = (layout_.board.w - 5.f * layout_.gap) / 6.f;
    const SDL_Color nearRed{198, 32, 36, 255};
    auto drawSymbol = [&](float x, float y, int row, int symbol, bool hot) {
        if (row < 0 || row >= 6 || symbol < 1 || symbol > 6)
            return;
        Rect box{x, y, tile, tile};
        fill(box, pal.tile);
        if (SDL_Texture* texture = glyph(sets_[row], symbol)) {
            const float inset = tile * 0.1f;
            SDL_FRect dest{x + inset, y + inset, tile - 2 * inset, tile - 2 * inset};
            SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
        }
        stroke(box, hot ? pal.accent : pal.border, hot ? 3 : 2);
    };
    auto relationCell = [&](HintKind kind, float x, float y, bool hot) {
        Rect box{x, y, tile, tile};
        fill(box, pal.slot);
        stroke(box, hot ? pal.accent : pal.border, hot ? 3 : 2);
        if (kind == HintKind::Near) {
            doubleArrow(renderer_, x + tile * 0.12f, y + tile * 0.5f, tile * 0.76f, tile * 0.34f, nearRed);
        } else if (kind == HintKind::LeftOf) {
            for (int i = 0; i < 3; ++i)
                fillDisk(renderer_, x + tile * (0.26f + i * 0.24f), y + tile * 0.5f, tile * 0.09f, nearRed);
        }
    };

    const float cellW = tile * 3.f;
    const float strideX = cellW + layout_.gap;
    const float strideY = tile + layout_.gap;
    const auto& horiz = logic_.horizontal();
    for (int i = 0; i < static_cast<int>(horiz.size()) && i < 24; ++i) {
        if (horiz[static_cast<size_t>(i)].hidden != logic_.showHidden())
            continue;
        const int col = i % 3;
        const int row = i / 3;
        const float x = layout_.horiz.x + col * strideX;
        const float y = layout_.horiz.y + row * strideY;
        const HintVisual visual = logic_.rules()[static_cast<size_t>(horiz[static_cast<size_t>(i)].ruleIndex)]->visual();
        const bool hot = hoverHoriz_ == i;
        if (visual.kind == HintKind::Between) {
            drawSymbol(x, y, visual.row1, visual.thing1, hot);
            drawSymbol(x + tile, y, visual.row3, visual.thing3, hot);
            drawSymbol(x + 2 * tile, y, visual.row2, visual.thing2, hot);
        } else {
            drawSymbol(x, y, visual.row1, visual.thing1, hot);
            relationCell(visual.kind, x + tile, y, hot);
            drawSymbol(x + 2 * tile, y, visual.row2, visual.thing2, hot);
        }
    }

    const float vStride = tile + layout_.gap;
    const auto& vert = logic_.vertical();
    for (int i = 0; i < static_cast<int>(vert.size()) && i < 15; ++i) {
        if (vert[static_cast<size_t>(i)].hidden != logic_.showHidden())
            continue;
        const float x = layout_.vert.x + i * vStride;
        const float y = layout_.vert.y;
        const HintVisual visual = logic_.rules()[static_cast<size_t>(vert[static_cast<size_t>(i)].ruleIndex)]->visual();
        const bool hot = hoverVert_ == i;
        drawSymbol(x, y, visual.row1, visual.thing1, hot);
        drawSymbol(x, y + tile, visual.row2, visual.thing2, hot);
    }
}

void App::loadBackground() {
    if (background_) {
        SDL_DestroyTexture(background_);
        background_ = nullptr;
        backgroundW_ = backgroundH_ = 0;
    }
    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(8), MAKEINTRESOURCEW(10));
    if (!resource)
        return;
    HGLOBAL loaded = LoadResource(nullptr, resource);
    const DWORD size = SizeofResource(nullptr, resource);
    void* bytes = LockResource(loaded);
    if (!bytes || size < 32)
        return;
    int width = 0, height = 0, channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(static_cast<const stbi_uc*>(bytes), static_cast<int>(size), &width, &height, &channels, 4);
    if (!pixels)
        return;
    SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels, width, height, 32, width * 4, SDL_PIXELFORMAT_RGBA32);
    if (surface) {
        background_ = SDL_CreateTextureFromSurface(renderer_, surface);
        if (background_) {
            SDL_SetTextureBlendMode(background_, SDL_BLENDMODE_BLEND);
            backgroundW_ = width;
            backgroundH_ = height;
        }
        SDL_FreeSurface(surface);
    }
    stbi_image_free(pixels);
}

void App::presentBackground(int width, int height) {
    if (!background_ || backgroundW_ <= 0 || backgroundH_ <= 0 || width <= 0 || height <= 0)
        return;
    const float iw = static_cast<float>(backgroundW_);
    const float ih = static_cast<float>(backgroundH_);
    const float winAspect = static_cast<float>(width) / static_cast<float>(height);
    const float imgAspect = iw / ih;
    SDL_Rect src{0, 0, backgroundW_, backgroundH_};
    if (winAspect < imgAspect) {
        // Window too narrow: crop left and right equally.
        const float srcW = ih * winAspect;
        src.x = static_cast<int>(std::lround((iw - srcW) * 0.5f));
        src.w = std::max(1, static_cast<int>(std::lround(srcW)));
        src.x = std::clamp(src.x, 0, std::max(0, backgroundW_ - src.w));
    } else if (winAspect > imgAspect) {
        // Window too short: crop top:bottom = 1:2.
        const float srcH = iw / winAspect;
        const float crop = ih - srcH;
        src.y = static_cast<int>(std::lround(crop * (1.f / 3.f)));
        src.h = std::max(1, static_cast<int>(std::lround(srcH)));
        src.y = std::clamp(src.y, 0, std::max(0, backgroundH_ - src.h));
    }
    SDL_Rect dst{0, 0, width, height};
    SDL_RenderCopy(renderer_, background_, &src, &dst);
}

void App::presentWelcome(int width, int height) {
    const Palette pal = colors();
    // When the splash background is available it already carries the decorative tiles.
    if (!background_) {
        const bool dark = darkNow();
        struct Spot {
            const char* set;
            int symbol;
            float x;
            float y;
            float size;
            bool faint;
        };
        static const Spot spots[] = {
            {"flags", 1, 0.08f, 0.16f, 0.13f, false},
            {"houses", 3, 0.18f, 0.34f, 0.11f, false},
            {"dice", 5, 0.07f, 0.52f, 0.12f, false},
            {"animals", 1, 0.17f, 0.70f, 0.12f, false},
            {"colors", 4, 0.08f, 0.86f, 0.11f, false},
            {"sports", 6, 0.92f, 0.14f, 0.13f, false},
            {"flags", 3, 0.82f, 0.32f, 0.11f, false},
            {"roman", 6, 0.93f, 0.50f, 0.12f, false},
            {"houses", 5, 0.82f, 0.68f, 0.12f, false},
            {"operators", 1, 0.93f, 0.86f, 0.11f, false},
            {"letters", 1, 0.28f, 0.08f, 0.09f, false},
            {"digits", 6, 0.72f, 0.08f, 0.09f, false},
            {"sports", 1, 0.30f, 0.94f, 0.10f, false},
            {"animals", 6, 0.70f, 0.94f, 0.10f, false},
            {"flags", 5, 0.22f, 0.50f, 0.18f, true},
            {"houses", 1, 0.78f, 0.48f, 0.18f, true},
        };
        const float unit = std::min(static_cast<float>(width), static_cast<float>(height));
        for (const Spot& spot : spots) {
            SDL_Texture* texture = glyph(spot.set, spot.symbol);
            if (!texture)
                continue;
            const float size = spot.size * unit;
            const Uint8 tint = spot.faint ? static_cast<Uint8>(dark ? 150 : 170) : static_cast<Uint8>(dark ? 230 : 210);
            SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            SDL_SetTextureColorMod(texture, tint, tint, tint);
            SDL_SetTextureAlphaMod(texture, 255);
            SDL_FRect dest{spot.x * width - size * 0.5f, spot.y * height - size * 0.5f, size, size};
            SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
            SDL_SetTextureColorMod(texture, 255, 255, 255);
        }
    }
    const MenuGeom menu = menuGeom(width, height);
    const SDL_Color titleInk{255, 255, 255, 255};
    const SDL_Color creditInk{236, 236, 240, 255};
    const SDL_Color linkInk{160, 210, 255, 255};
    const float lineGap = menu.lineSize + 8.f * (menu.lineSize / 20.f);
    drawTextOutlined("Einstein Puzzle", static_cast<int>(menu.titleSize), titleInk, 0, menu.titleY, static_cast<float>(width), menu.titleSize, true);
    float creditY = menu.titleY + menu.titleSize + 10.f * (menu.lineSize / 20.f);
    drawTextOutlined("Based on Einstein Puzzle 2.0 by Flowix", static_cast<int>(menu.lineSize), creditInk, 0, creditY, static_cast<float>(width), lineGap, true);
    creditY += lineGap;
    drawTextOutlined("Windows 10 and Windows 11 (64-bit) adaptation by Mumaguma", static_cast<int>(menu.lineSize), titleInk, 0, creditY, static_cast<float>(width), lineGap, true);
    creditY += lineGap;
    drawTextOutlined("https://github.com/mumaguma/einstein", static_cast<int>(menu.lineSize), linkInk, 0, creditY, static_cast<float>(width), lineGap, true);
    const char* items[] = {"New game", "Load game", "Hall of fame", "Rules", "Options", "About", "Exit"};
    float y = menu.buttonsY;
    for (int i = 0; i < 7; ++i) {
        button(Rect{menu.x, y, menu.bw, menu.bh}, items[i], true, 0.48f);
        y += menu.bh + menu.gap;
    }
}

void App::presentChrome() {
    const Palette pal = colors();
    drawTextOutlined("Einstein Puzzle", static_cast<int>(layout_.title.h * 0.62f), pal.title,
                     layout_.title.x, layout_.title.y, layout_.title.w, layout_.title.h, false);
    const std::string clock = clockText(logic_.elapsedMs());
    const int clockPx = static_cast<int>(std::clamp(layout_.timer.h * 0.5f, 18.f, 40.f));
    SDL_Texture* clockTex = text(clock, clockPx, {255, 255, 255, 255});
    int tw = 0, th = 0;
    if (clockTex)
        SDL_QueryTexture(clockTex, nullptr, nullptr, &tw, &th);
    const float padX = std::max(8.f, layout_.timer.h * 0.14f);
    const float padY = std::max(3.f, layout_.timer.h * 0.1f);
    const float hintsRight = layout_.horiz.x + layout_.horiz.w;
    const float boxW = std::min(hintsRight - layout_.title.x, static_cast<float>(tw) + padX * 2.f);
    const float boxH = std::min(layout_.timer.h, static_cast<float>(th) + padY * 2.f);
    const float boxX = hintsRight - boxW;
    const float boxY = layout_.timer.y + (layout_.timer.h - boxH) * 0.5f;
    drawTextOutlined(clock, clockPx, {255, 255, 255, 255}, boxX, boxY, boxW, boxH, true);
    const char* labelsOn[] = {"Undo", "Pause", "Switch", "Save", "Options", "Help", "Exit"};
    const char* labelsOff[] = {"Pause", "Switch", "Save", "Options", "Help", "Exit"};
    for (int i = 0; i < layout_.buttonCount; ++i) {
        const char* label = layout_.undoOn ? labelsOn[i] : labelsOff[i];
        bool enabled = true;
        if (layout_.undoOn && i == 0)
            enabled = !undo_.empty();
        if (awaitingUndo_ && layout_.undoOn && i == 0 && enabled) {
            fill(layout_.buttons[i], pal.accent);
            stroke(layout_.buttons[i], {255, 255, 255, 255}, 3);
            drawText(label, static_cast<int>(layout_.buttons[i].h * 0.56f), {255, 255, 255, 255},
                     layout_.buttons[i].x, layout_.buttons[i].y, layout_.buttons[i].w, layout_.buttons[i].h, true);
        } else {
            button(layout_.buttons[i], label, enabled, 0.56f);
        }
    }
}

void App::presentModal() {
    if (modal_ == Modal::None)
        return;
    const Palette pal = colors();
    int rw = 0, rh = 0;
    SDL_GetRendererOutputSize(renderer_, &rw, &rh);
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    fill(Rect{0, 0, static_cast<float>(rw), static_cast<float>(rh)}, pal.overlay);
    const Rect panel = panelFor(modal_, rw, rh);
    fill(panel, pal.window);
    stroke(panel, pal.border, 3);

    auto line = [&](const std::string& value, float y, int size, SDL_Color color, bool center = true) {
        drawText(value, size, color, panel.x + 16, panel.y + y, panel.w - 32, static_cast<float>(size + 8), center);
    };

    if (modal_ == Modal::Pause) {
        const int title = std::clamp(static_cast<int>(panel.h * 0.14f), 26, 40);
        const int body = std::clamp(static_cast<int>(panel.h * 0.09f), 18, 28);
        line("Game paused", panel.h * 0.16f, title, pal.title);
        line("Click or press any key", panel.h * 0.16f + title + 14.f, body, pal.muted);
    } else if (modal_ == Modal::Message) {
        line(message_, panel.h * 0.18f, dialogTitle(panel), pal.title);
        Rect ok{panel.x + panel.w * 0.35f, panel.y + panel.h - 56, panel.w * 0.3f, 40};
        button(ok, "OK", true);
    } else if (modal_ == Modal::Lose) {
        const int title = std::clamp(static_cast<int>(panel.h * 0.2f), 22, 36);
        line("You have lost", panel.h * 0.16f, title, pal.bad);
        Rect again, retry, leave;
        loseButtons(panel, again, retry, leave);
        button(again, "New game", true, 0.56f);
        button(retry, "Try again", true, 0.56f);
        button(leave, "Exit", true, 0.56f);
    } else if (modal_ == Modal::Win) {
        const int title = std::clamp(static_cast<int>(panel.h * 0.16f), 18, 28);
        line("Congratulations, you have won!", panel.h * 0.18f, title, pal.good);
        Rect ok = nameOk(panel);
        button(ok, "Continue", true);
    } else if (modal_ == Modal::SaveChoice) {
        line("Save this game", panel.h * 0.08f, dialogTitle(panel), pal.title);
        button(choiceButton(panel, 0), "Save in the app", true, 0.52f);
        button(choiceButton(panel, 1), "Save to a file", true, 0.52f);
        button(choiceButton(panel, 2), "Cancel", true, 0.52f);
    } else if (modal_ == Modal::Name || modal_ == Modal::SaveName) {
        line(modal_ == Modal::Name ? "Enter your name" : "Enter a name for this game", panel.h * 0.1f, 22, pal.title);
        Rect field = nameField(panel);
        fill(field, pal.tile);
        stroke(field, pal.accent, 2);
        drawText(typing_.empty() ? " " : typing_, 22, pal.ink, field.x + 8, field.y, field.w - 16, field.h, false);
        button(nameOk(panel), "OK", true);
    } else if (modal_ == Modal::Scores) {
        line("Hall of fame", panel.h * 0.02f, dialogTitle(panel), pal.title);
        const float rowH = listRowH(panel.h);
        const float maxScroll = scoresMaxScroll(panel.h);
        scoresScroll_ = std::clamp(scoresScroll_, 0.f, maxScroll);
        const float listTop = panel.y + rowH + 16.f;
        const float listH = panel.h - (listTop - panel.y) - rowH - 20.f;
        const SDL_Rect clip{
            static_cast<int>(panel.x),
            static_cast<int>(listTop),
            static_cast<int>(panel.w - (maxScroll > 0.f ? 18.f : 0.f)),
            static_cast<int>(std::max(0.f, listH)),
        };
        SDL_RenderSetClipRect(renderer_, &clip);
        if (scores_.empty())
            drawText("No finished games yet.", dialogBody(panel), pal.muted, panel.x + 20, listTop + 8, panel.w - 40, rowH, false);
        const int rowPx = static_cast<int>(std::clamp(rowH * 0.48f, 18.f, 30.f));
        for (int i = 0; i < kScoreSlots; ++i) {
            const float y = listTop + i * rowH - scoresScroll_;
            if (y + rowH < listTop || y > listTop + listH)
                continue;
            std::string row = std::to_string(i + 1) + ".  ";
            if (i < static_cast<int>(scores_.size()))
                row += clockText(scores_[static_cast<size_t>(i)].seconds * 1000) + "   " + scores_[static_cast<size_t>(i)].name;
            else
                row += "-- Empty slot --";
            SDL_Color color = (i == scoreHighlight_) ? pal.accent : pal.ink;
            drawText(row, rowPx, color, panel.x + 20, y, panel.w - 48, rowH, false);
        }
        SDL_RenderSetClipRect(renderer_, nullptr);
        if (maxScroll > 0.f) {
            Rect track{panel.x + panel.w - 16, listTop, 6, listH};
            fill(track, pal.slot);
            const float content = kScoreSlots * rowH;
            const float thumbH = std::max(28.f, listH * listH / content);
            const float thumbY = listTop + (scoresScroll_ / maxScroll) * (listH - thumbH);
            fill(Rect{track.x, thumbY, track.w, thumbH}, pal.accent);
        }
        button(Rect{panel.x + panel.w * 0.35f, panel.y + panel.h - listRowH(panel.h) - 12.f, panel.w * 0.3f, listRowH(panel.h)}, "Close", true);
    } else if (modal_ == Modal::About) {
        const int title = dialogTitle(panel);
        const int body = dialogBody(panel);
        const float step = static_cast<float>(body) + 14.f;
        float y = panel.h * 0.04f;
        line("Einstein Puzzle", y, title, pal.title);
        y += static_cast<float>(title) + 16.f;
        line("Based on Einstein Puzzle 2.0 by Flowix", y, body, pal.ink);
        y += step;
        line("Windows 10 and Windows 11 (64-bit) adaptation by Mumaguma", y, body, pal.ink);
        y += step;
        line("Copyright (C) 2003-2005 Alexander Babichev, Flowix", y, body, pal.ink);
        y += step;
        line("Copyright (C) 2026 mumaguma", y, body, pal.ink);
        y += step;
        line("https://github.com/mumaguma/einstein", y, body, pal.accent);
        y += step;
        line("Licensed under GNU GPL version 2 or later", y, body, pal.ink);
        y += step;
        line("UI font: Source Sans 3 (SIL Open Font License 1.1).", y, body, pal.muted);
        y += step;
        line("Sounds by Kenney, jayfrosting, and Pixel-boy (CC0).", y, body, pal.muted);
        y += step;
        line("Development assisted by Cursor and Grok.", y, body, pal.muted);
        y += step;
        line("This program comes with no warranty.", y, body, pal.muted);
        button(Rect{panel.x + panel.w * 0.35f, panel.y + panel.h - listRowH(panel.h) - 12.f, panel.w * 0.3f, listRowH(panel.h)}, "Close", true, 0.5f);
    } else if (modal_ == Modal::Rules) {
        line("Rules", panel.h * 0.02f, dialogTitle(panel), pal.title);
        const int size = dialogBody(panel);
        const float lineH = static_cast<float>(size) + 8.f;
        TTF_Font* font = fontAt(size);
        const int wrapW = static_cast<int>(panel.w - 48);
        const float tile = std::clamp(std::min(panel.w * 0.072f, panel.h * 0.072f), 44.f, 72.f);
        const SDL_Color nearRed{198, 32, 36, 255};
        auto setFor = [&](int row) {
            const std::string id = playing_ ? sets_[row] : settings_.rowSets[row];
            return knownSet(id) ? id : std::string(kDefaults[row]);
        };
        auto sampleTile = [&](float sx, float sy, int row, int symbol) {
            Rect box{sx, sy, tile, tile};
            fill(box, pal.tile);
            if (SDL_Texture* texture = glyph(setFor(row), symbol)) {
                const float inset = tile * 0.1f;
                SDL_FRect dest{sx + inset, sy + inset, tile - 2 * inset, tile - 2 * inset};
                SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
            }
            stroke(box, pal.border, 2);
        };
        auto sampleMark = [&](HintKind kind, float sx, float sy) {
            Rect box{sx, sy, tile, tile};
            fill(box, pal.slot);
            stroke(box, pal.border, 2);
            if (kind == HintKind::Near)
                doubleArrow(renderer_, sx + tile * 0.12f, sy + tile * 0.5f, tile * 0.76f, tile * 0.34f, nearRed);
            else if (kind == HintKind::LeftOf) {
                for (int i = 0; i < 3; ++i)
                    fillDisk(renderer_, sx + tile * (0.26f + i * 0.24f), sy + tile * 0.5f, tile * 0.09f, nearRed);
            }
        };
        auto drawSample = [&](RuleSample sample, float sx, float sy) {
            if (sample == RuleSample::Under) {
                sampleTile(sx, sy, 4, 1);
                sampleTile(sx, sy + tile, 5, 3);
            } else if (sample == RuleSample::Near) {
                sampleTile(sx, sy, 0, 1);
                sampleMark(HintKind::Near, sx + tile, sy);
                sampleTile(sx + tile * 2.f, sy, 1, 2);
            } else if (sample == RuleSample::LeftOf) {
                sampleTile(sx, sy, 2, 1);
                sampleMark(HintKind::LeftOf, sx + tile, sy);
                sampleTile(sx + tile * 2.f, sy, 3, 4);
            } else if (sample == RuleSample::Between) {
                sampleTile(sx, sy, 0, 2);
                sampleTile(sx + tile, sy, 1, 3);
                sampleTile(sx + tile * 2.f, sy, 2, 4);
            }
        };
        struct RuleRow {
            std::string text;
            RuleSample sample = RuleSample::None;
            float h = 0;
        };
        std::vector<RuleRow> rows;
        for (int i = 0; i < kRuleCount; ++i) {
            if (i)
                rows.push_back(RuleRow{"", RuleSample::None, lineH * 0.55f});
            for (const auto& wrapped : wrapText(font, kRuleBlocks[i].text, wrapW))
                rows.push_back(RuleRow{wrapped, RuleSample::None, lineH});
            if (kRuleBlocks[i].sample != RuleSample::None) {
                const float h = (kRuleBlocks[i].sample == RuleSample::Under ? tile * 2.f : tile) + 12.f;
                rows.push_back(RuleRow{"", kRuleBlocks[i].sample, h});
            }
        }
        float content = 0.f;
        for (const auto& row : rows)
            content += row.h;
        const float listTop = panel.y + static_cast<float>(dialogTitle(panel)) + 24.f;
        const float listBottom = panel.y + panel.h - listRowH(panel.h) - 22.f;
        const float listH = std::max(0.f, listBottom - listTop);
        const float maxScroll = std::max(0.f, content - listH);
        rulesScroll_ = std::clamp(rulesScroll_, 0.f, maxScroll);
        rulesContent_ = content;
        rulesListTop_ = listTop;
        rulesListH_ = listH;
        const float scrollGutter = maxScroll > 0.f ? 18.f : 0.f;
        const SDL_Rect clip{
            static_cast<int>(panel.x),
            static_cast<int>(listTop),
            static_cast<int>(panel.w - scrollGutter),
            static_cast<int>(std::max(0.f, listH)),
        };
        SDL_RenderSetClipRect(renderer_, &clip);
        float y = listTop - rulesScroll_;
        for (const auto& row : rows) {
            if (y + row.h > listTop && y < listTop + listH) {
                if (row.sample != RuleSample::None)
                    drawSample(row.sample, panel.x + 20.f, y + 4.f);
                else if (!row.text.empty())
                    drawText(row.text, size, pal.ink, panel.x + 20, y, panel.w - 40.f - scrollGutter, lineH, false);
            }
            y += row.h;
        }
        SDL_RenderSetClipRect(renderer_, nullptr);
        if (maxScroll > 0.f) {
            Rect track{panel.x + panel.w - 16, listTop, 6, listH};
            fill(track, pal.slot);
            const float thumbH = std::max(28.f, listH * listH / content);
            const float thumbY = listTop + (rulesScroll_ / maxScroll) * (listH - thumbH);
            fill(Rect{track.x, thumbY, track.w, thumbH}, pal.accent);
            rulesThumb_ = {track.x - 4.f, thumbY, track.w + 8.f, thumbH};
            rulesTrack_ = {track.x - 4.f, listTop, track.w + 8.f, listH};
        } else {
            rulesThumb_ = {};
            rulesTrack_ = {};
        }
        button(Rect{panel.x + panel.w * 0.35f, panel.y + panel.h - listRowH(panel.h) - 12.f, panel.w * 0.3f, listRowH(panel.h)}, "Close", true, 0.52f);
    } else if (modal_ == Modal::Options) {
        const OptionsGeom opt = optionsGeom(panel);
        line("Options", panel.h * 0.012f, opt.title, pal.title);
        const char* mode = settings_.display == DisplayMode::Light ? "Light mode"
            : settings_.display == DisplayMode::Dark ? "Dark mode" : "Follow system settings";
        line(std::string("Display mode: ") + mode, opt.displayLabelY, opt.body, pal.ink, false);
        button(opt.light, "Light", true, 0.52f);
        button(opt.dark, "Dark", true, 0.52f);
        button(opt.follow, "Follow system", true, 0.52f);
        button(opt.contrast, std::string("High contrast: ") + (settings_.highContrast ? "on" : "off"), true, 0.5f);
        button(opt.mistake, std::string("Wrong move ends game: ") + (settings_.failOnMistake ? "on" : "off"), true, 0.5f);
        button(opt.full, std::string("Full screen: ") + (settings_.fullscreen ? "on" : "off"), true, 0.52f);
        line("Volume: " + std::to_string(settings_.volume), opt.volumeLabelY, opt.note, pal.ink, false);
        fill(opt.volume, pal.slot);
        fill(Rect{opt.volume.x, opt.volume.y, opt.volume.w * (settings_.volume / 100.f), opt.volume.h}, pal.accent);
        for (int i = 0; i < 6; ++i) {
            const std::string id = playing_ ? sets_[i] : settings_.rowSets[i];
            const Rect& row = opt.rows[i];
            fill(row, pal.button);
            stroke(row, pal.border, 2);
            const float icon = std::max(22.f, row.h - 12.f);
            const float iconsW = 6.f * icon + 5.f * 4.f;
            drawText("Row " + std::to_string(i + 1) + ": " + setLabel(id), static_cast<int>(row.h * 0.48f), pal.buttonInk,
                     row.x + 10, row.y, row.w - iconsW - 22, row.h, false);
            float ix = row.x + row.w - 8.f - iconsW;
            const float iy = row.y + (row.h - icon) * 0.5f;
            for (int symbol = 1; symbol <= 6; ++symbol) {
                if (SDL_Texture* texture = glyph(id, symbol)) {
                    SDL_FRect dest{ix, iy, icon, icon};
                    SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
                }
                ix += icon + 4.f;
            }
        }
        button(opt.importFolder, "Import folder", true, 0.5f);
        button(opt.importZip, "Import zip", true, 0.5f);
        button(opt.close, "Close", true, 0.52f);
    } else if (modal_ == Modal::PickSet) {
        const PickerMetrics pick = pickerMetrics(panel.h);
        line("Choose a set for row " + std::to_string(pickRow_ + 1), panel.h * 0.015f, dialogTitle(panel), pal.title);
        const float maxScroll = pickerMaxScroll(panel.h);
        pickerScroll_ = std::clamp(pickerScroll_, 0.f, maxScroll);
        std::vector<std::pair<std::string, std::string>> choices;
        const char* ids[] = {"digits", "letters", "roman", "dice", "colors", "circles", "triangles", "diamonds", "operators", "animals", "houses", "flags", "sports", "cards", "ranks", "planets"};
        for (const char* id : ids)
            choices.emplace_back(id, builtinSetName(id));
        for (const auto& imported : listImportedSets())
            choices.emplace_back(imported.id, imported.name);
        const float listTop = panel.y + pick.top;
        const float listH = panel.h - pick.top - pick.footer;
        const SDL_Rect clip{
            static_cast<int>(panel.x),
            static_cast<int>(listTop),
            static_cast<int>(panel.w),
            static_cast<int>(std::max(0.f, listH)),
        };
        SDL_RenderSetClipRect(renderer_, &clip);
        const float iconsW = 6.f * pick.icon + 5.f * 4.f;
        const float rowW = panel.w - (maxScroll > 0.f ? 36.f : 28.f);
        float y = pick.top - pickerScroll_;
        for (const auto& choice : choices) {
            bool used = false;
            for (int i = 0; i < 6; ++i) {
                const std::string& current = playing_ ? sets_[i] : settings_.rowSets[i];
                if (i != pickRow_ && current == choice.first)
                    used = true;
            }
            Rect row{panel.x + 16, panel.y + y, rowW, pick.row};
            if (y + pick.row > pick.top && y < pick.top + listH) {
                fill(row, used ? pal.slot : pal.button);
                stroke(row, used ? pal.muted : pal.border, 2);
                const std::string label = used ? choice.second + " (in use)" : choice.second;
                drawText(label, pick.label, used ? pal.muted : pal.buttonInk, row.x + 10, row.y, row.w - iconsW - 18, row.h, false);
                float ix = row.x + row.w - 8.f - iconsW;
                const float iy = row.y + (row.h - pick.icon) * 0.5f;
                for (int symbol = 1; symbol <= 6; ++symbol) {
                    if (SDL_Texture* texture = glyph(choice.first, symbol)) {
                        if (used)
                            SDL_SetTextureAlphaMod(texture, 120);
                        SDL_FRect dest{ix, iy, pick.icon, pick.icon};
                        SDL_RenderCopyF(renderer_, texture, nullptr, &dest);
                        if (used)
                            SDL_SetTextureAlphaMod(texture, 255);
                    }
                    ix += pick.icon + 4.f;
                }
            }
            y += pick.stride;
        }
        SDL_RenderSetClipRect(renderer_, nullptr);
        if (maxScroll > 0.f) {
            Rect track{panel.x + panel.w - 16, listTop, 6, listH};
            fill(track, pal.slot);
            const float content = choices.size() * pick.stride;
            const float thumbH = std::max(28.f, listH * listH / content);
            const float thumbY = listTop + (pickerScroll_ / maxScroll) * (listH - thumbH);
            fill(Rect{track.x, thumbY, track.w, thumbH}, pal.accent);
        }
        button(Rect{panel.x + panel.w * 0.35f, panel.y + panel.h - pick.footer + 12.f, panel.w * 0.3f, pick.footer - 24.f}, "Back", true);
    } else if (modal_ == Modal::Load) {
        const int titlePx = dialogTitle(panel);
        const float titleY = panel.h * 0.02f;
        line("Saved in the app", titleY, titlePx, pal.title);
        const float rowH = listRowH(panel.h);
        const float maxScroll = loadMaxScroll(panel.h, static_cast<int>(saves_.size()));
        loadScroll_ = std::clamp(loadScroll_, 0.f, maxScroll);
        const float listTop = panel.y + titleY + static_cast<float>(titlePx) + 18.f;
        const float listH = panel.h - (listTop - panel.y) - rowH * 2.4f - 16.f;
        const SDL_Rect clip{
            static_cast<int>(panel.x),
            static_cast<int>(listTop),
            static_cast<int>(panel.w),
            static_cast<int>(std::max(0.f, listH)),
        };
        SDL_RenderSetClipRect(renderer_, &clip);
        if (saves_.empty())
            drawText("There are no saved games.", dialogBody(panel), pal.muted, panel.x + 20, listTop + 8, panel.w - 40, rowH, false);
        for (int i = 0; i < static_cast<int>(saves_.size()); ++i) {
            const float y = listTop + i * rowH - loadScroll_;
            if (y + rowH - 4.f < listTop || y > listTop + listH)
                continue;
            button(Rect{panel.x + 20, y, panel.w - (maxScroll > 0.f ? 44.f : 40.f), rowH - 6.f},
                   saves_[static_cast<size_t>(i)].title, true, 0.52f);
        }
        SDL_RenderSetClipRect(renderer_, nullptr);
        if (maxScroll > 0.f) {
            Rect track{panel.x + panel.w - 16, listTop, 6, listH};
            fill(track, pal.slot);
            const float content = saves_.size() * rowH;
            const float thumbH = std::max(28.f, listH * listH / content);
            const float thumbY = listTop + (loadScroll_ / maxScroll) * (listH - thumbH);
            fill(Rect{track.x, thumbY, track.w, thumbH}, pal.accent);
        }
        button(Rect{panel.x + 20, panel.y + panel.h - rowH * 2.3f, panel.w - 40, rowH - 4.f}, "Import from file", true, 0.52f);
        button(Rect{panel.x + panel.w * 0.35f, panel.y + panel.h - rowH - 8.f, panel.w * 0.3f, rowH - 4.f}, "Close", true, 0.52f);
    }
}

void App::draw() {
    int rw = 0, rh = 0;
    SDL_GetRendererOutputSize(renderer_, &rw, &rh);
    layout_.undoOn = playing_ && !settings_.failOnMistake;
    layoutFor(rw, rh);
    const Palette pal = colors();
    SDL_SetRenderDrawColor(renderer_, pal.window.r, pal.window.g, pal.window.b, 255);
    SDL_RenderClear(renderer_);
    presentBackground(rw, rh);
    if (!playing_)
        presentWelcome(rw, rh);
    else {
        presentChrome();
        presentBoard();
        presentHints();
    }
    presentModal();
    SDL_RenderPresent(renderer_);
}

void App::pushUndo() {
    undo_.push_back(logic_.capture());
}

void App::afterMove(bool changed) {
    if (!changed)
        return;
    if (!logic_.possibilities().isValid(logic_.solved())) {
        playSfx(Sfx::Lose);
        logic_.markIneligible();
        if (settings_.failOnMistake)
            modal_ = Modal::Lose;
        else
            awaitingUndo_ = true;
        return;
    }
    if (logic_.possibilities().isSolved())
        openWin();
}

void App::clickBoard(float x, float y, int button) {
    if (awaitingUndo_)
        return;
    const float tile = (layout_.board.w - 5.f * layout_.gap) / 6.f;
    if (!layout_.board.contains(x, y))
        return;
    const float lx = x - layout_.board.x;
    const float ly = y - layout_.board.y;
    const int col = static_cast<int>(lx / (tile + layout_.gap));
    const int row = static_cast<int>(ly / (tile + layout_.gap));
    if (col < 0 || row < 0 || col >= 6 || row >= 6)
        return;
    const float cx = lx - col * (tile + layout_.gap);
    const float cy = ly - row * (tile + layout_.gap);
    if (cx >= tile || cy >= tile)
        return;
    if (logic_.possibilities().isDefined(col, row))
        return;
    float sy = cy - tile / 6.f;
    if (sy < 0 || sy >= (tile / 3.f) * 2.f)
        return;
    const int subCol = static_cast<int>(cx / (tile / 3.f));
    const int subRow = static_cast<int>(sy / (tile / 3.f));
    if (subCol < 0 || subCol > 2 || subRow < 0 || subRow > 1)
        return;
    const int element = subRow * 3 + subCol + 1;
    pushUndo();
    bool changed = false;
    if (button == SDL_BUTTON_LEFT) {
        changed = logic_.place(col, row, element);
        if (changed) playSfx(Sfx::Place);
    } else if (button == SDL_BUTTON_RIGHT) {
        changed = logic_.excludeMark(col, row, element);
        if (changed) playSfx(Sfx::Exclude);
    }
    if (!changed)
        undo_.pop_back();
    afterMove(changed);
}

void App::clickHints(float x, float y, int button) {
    if (button != SDL_BUTTON_RIGHT)
        return;
    const float tile = (layout_.board.w - 5.f * layout_.gap) / 6.f;
    if (layout_.horiz.contains(x, y)) {
        const float cellW = tile * 3.f;
        const float strideX = cellW + layout_.gap;
        const float strideY = tile + layout_.gap;
        const int col = static_cast<int>((x - layout_.horiz.x) / strideX);
        const int row = static_cast<int>((y - layout_.horiz.y) / strideY);
        if (col < 0 || row < 0 || col >= 3 || row >= 8)
            return;
        if ((x - layout_.horiz.x) - col * strideX >= cellW)
            return;
        if ((y - layout_.horiz.y) - row * strideY >= tile)
            return;
        const int index = row * 3 + col;
        if (index < 0 || index >= static_cast<int>(logic_.horizontal().size()))
            return;
        if (logic_.horizontal()[static_cast<size_t>(index)].hidden != logic_.showHidden())
            return;
        pushUndo();
        if (!logic_.toggleHint(true, index))
            undo_.pop_back();
        else
            playSfx(Sfx::Exclude);
        return;
    }
    if (layout_.vert.contains(x, y)) {
        const float stride = tile + layout_.gap;
        const int ordinal = static_cast<int>((x - layout_.vert.x) / stride);
        if (ordinal < 0)
            return;
        if ((x - layout_.vert.x) - ordinal * stride >= tile)
            return;
        if (y - layout_.vert.y >= tile * 2.f)
            return;
        const int index = ordinal;
        if (index < 0 || index >= static_cast<int>(logic_.vertical().size()))
            return;
        if (logic_.vertical()[static_cast<size_t>(index)].hidden != logic_.showHidden())
            return;
        pushUndo();
        if (!logic_.toggleHint(false, index))
            undo_.pop_back();
        else
            playSfx(Sfx::Exclude);
    }
}

void App::doUndo() {
    if (settings_.failOnMistake || undo_.empty() || !playing_)
        return;
    logic_.restore(undo_.back());
    undo_.pop_back();
    logic_.markIneligible();
    awaitingUndo_ = false;
    playSfx(Sfx::Click);
}

void App::startNew() {
    Random rng;
    logic_.newGame(rng);
    for (int i = 0; i < 6; ++i)
        sets_[i] = knownSet(settings_.rowSets[i]) ? settings_.rowSets[i] : kDefaults[i];
    undo_.clear();
    awaitingUndo_ = false;
    playing_ = true;
    modal_ = Modal::None;
    lastTick_ = SDL_GetTicks();
}

void App::tryAgain() {
    logic_.restart();
    undo_.clear();
    awaitingUndo_ = false;
    modal_ = Modal::None;
    lastTick_ = SDL_GetTicks();
}

void App::openWin() {
    playSfx(Sfx::Win);
    modal_ = Modal::Win;
}

void App::commitName() {
    const int seconds = logic_.elapsedMs() / 1000;
    scores_ = loadScores();
    scoreHighlight_ = -1;
    if (logic_.scoreEligible()) {
        const bool room = scores_.size() < kScoreSlots;
        const bool better = !scores_.empty() && seconds < scores_.back().seconds;
        if (room || better || scores_.empty())
            scoreHighlight_ = insertScore(scores_, typing_.empty() ? "Anonymous" : typing_, seconds);
    }
    scores_ = loadScores();
    scoresScroll_ = std::max(0.f, (scoreHighlight_ - 8) * kScoreRow);
    modal_ = Modal::Scores;
    under_ = Modal::None;
}

void App::commitSave() {
    std::string error;
    const std::string body = logic_.serialize(sets_);
    if (!writeSave(typing_.empty() ? "game" : typing_, body, error))
        message(error);
    else {
        playSfx(Sfx::Click);
        modal_ = Modal::None;
    }
}

void App::adoptLoaded(const std::string loaded[6], const std::string& note) {
    for (int i = 0; i < 6; ++i)
        sets_[i] = loaded[i];
    undo_.clear();
    awaitingUndo_ = false;
    playing_ = true;
    modal_ = Modal::None;
    lastTick_ = SDL_GetTicks();
    clearGlyphs();
    if (!note.empty())
        message(note);
}

void App::importSaveFile() {
    const std::wstring path = pickOpenSave();
    if (path.empty())
        return;
    std::string body;
    std::string error;
    if (!readBoundedSave(path, body, error)) {
        message(error);
        return;
    }
    std::string loaded[6];
    if (!logic_.deserialize(body, loaded, error)) {
        message(error.empty() ? "This file is not a game save." : error);
        return;
    }
    std::string note;
    for (int i = 0; i < 6; ++i) {
        if (!knownSet(loaded[i])) {
            loaded[i] = kDefaults[i];
            note = "A tile set from this save is missing. That row uses its original set.";
        }
    }
    adoptLoaded(loaded, note);
}

void App::saveToFile() {
    const std::wstring path = pickSaveGame();
    if (path.empty())
        return;
    std::string error;
    if (!writeTextFile(path, logic_.serialize(sets_), error))
        message(error);
    else {
        playSfx(Sfx::Click);
        modal_ = Modal::None;
    }
}

void App::loadSelected() {
    if (saveIndex_ < 0 || saveIndex_ >= static_cast<int>(saves_.size()))
        return;
    std::string body, error;
    if (!readSave(saves_[static_cast<size_t>(saveIndex_)].id, body, error)) {
        message(error);
        return;
    }
    std::string loaded[6];
    if (!logic_.deserialize(body, loaded, error)) {
        message(error);
        return;
    }
    std::string note;
    for (int i = 0; i < 6; ++i) {
        if (!knownSet(loaded[i])) {
            loaded[i] = kDefaults[i];
            note = "A tile set from this save is missing. That row uses its original set.";
        }
    }
    adoptLoaded(loaded, note);
}

void App::message(const std::string& text) {
    message_ = text;
    under_ = modal_;
    modal_ = Modal::Message;
}

void App::toggleFullscreen() {
    settings_.fullscreen = !settings_.fullscreen;
    applyDisplayNow();
    settings_.save();
}

void App::applyDisplayNow() {
    const bool full = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
    if (settings_.fullscreen && !full)
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
    else if (!settings_.fullscreen && full)
        SDL_SetWindowFullscreen(window_, 0);
}

void App::rememberWindow() {
    if (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN_DESKTOP)
        return;
    SDL_GetWindowPosition(window_, &settings_.windowX, &settings_.windowY);
    SDL_GetWindowSize(window_, &settings_.windowW, &settings_.windowH);
}

void App::clampWindowPlacement(int& x, int& y, int& w, int& h) {
    w = std::max(960, w);
    h = std::max(720, h);
    const int displays = SDL_GetNumVideoDisplays();
    if (displays <= 0) {
        x = SDL_WINDOWPOS_CENTERED;
        y = SDL_WINDOWPOS_CENTERED;
        return;
    }

    auto workFor = [](int index, SDL_Rect& work) {
        if (SDL_GetDisplayUsableBounds(index, &work) != 0)
            SDL_GetDisplayBounds(index, &work);
    };

    // Prefer the display that still shows the title-bar band of the saved window.
    SDL_Rect bestWork{};
    int bestOverlap = -1;
    const SDL_Rect titleBand{x, y, w, std::min(48, h)};
    for (int i = 0; i < displays; ++i) {
        SDL_Rect work{};
        workFor(i, work);
        const int left = std::max(titleBand.x, work.x);
        const int top = std::max(titleBand.y, work.y);
        const int right = std::min(titleBand.x + titleBand.w, work.x + work.w);
        const int bottom = std::min(titleBand.y + titleBand.h, work.y + work.h);
        const int overlap = std::max(0, right - left) * std::max(0, bottom - top);
        if (overlap > bestOverlap) {
            bestOverlap = overlap;
            bestWork = work;
        }
    }

    // Saved monitor gone / title bar off-screen: start at the primary work area.
    const int minTitlePixels = std::max(120, w / 5);
    if (bestOverlap < minTitlePixels) {
        workFor(0, bestWork);
        x = bestWork.x;
        y = bestWork.y;
    }

    w = std::min(w, bestWork.w);
    h = std::min(h, bestWork.h);
    x = std::clamp(x, bestWork.x, bestWork.x + bestWork.w - w);
    y = std::clamp(y, bestWork.y, bestWork.y + bestWork.h - h);
}

void App::click(float x, float y, int buttonId) {
    if (buttonId == SDL_BUTTON_LEFT)
        playSfx(Sfx::Click);
    if (modal_ != Modal::None) {
        int rw = 0, rh = 0;
        SDL_GetRendererOutputSize(renderer_, &rw, &rh);
        const Rect panel = panelFor(modal_, rw, rh);
        if (modal_ == Modal::Pause) {
            modal_ = Modal::None;
            lastTick_ = SDL_GetTicks();
            return;
        }
        if (modal_ == Modal::Message) {
            modal_ = under_;
            under_ = Modal::None;
            return;
        }
        if (modal_ == Modal::Lose && buttonId == SDL_BUTTON_LEFT) {
            Rect a, b, c;
            loseButtons(panel, a, b, c);
            if (a.contains(x, y)) startNew();
            else if (b.contains(x, y)) tryAgain();
            else if (c.contains(x, y)) { playing_ = false; modal_ = Modal::None; }
            return;
        }
        if (modal_ == Modal::Win && buttonId == SDL_BUTTON_LEFT) {
            const int seconds = logic_.elapsedMs() / 1000;
            scores_ = loadScores();
            const bool qualifies = scores_.size() < kScoreSlots || seconds < scores_.back().seconds;
            if (logic_.scoreEligible() && qualifies) {
                typing_.clear();
                SDL_StartTextInput();
                modal_ = Modal::Name;
            } else {
                scoreHighlight_ = -1;
                scoresScroll_ = 0;
                modal_ = Modal::Scores;
            }
            return;
        }
        if (modal_ == Modal::SaveChoice && buttonId == SDL_BUTTON_LEFT) {
            if (choiceButton(panel, 0).contains(x, y)) {
                typing_.clear();
                SDL_StartTextInput();
                modal_ = Modal::SaveName;
            } else if (choiceButton(panel, 1).contains(x, y))
                saveToFile();
            else if (choiceButton(panel, 2).contains(x, y))
                modal_ = Modal::None;
            return;
        }
        if ((modal_ == Modal::Name || modal_ == Modal::SaveName) && buttonId == SDL_BUTTON_LEFT) {
            if (nameOk(panel).contains(x, y)) {
                SDL_StopTextInput();
                if (modal_ == Modal::Name) commitName();
                else commitSave();
            }
            return;
        }
        if (modal_ == Modal::Scores && buttonId == SDL_BUTTON_LEFT) {
            const float rowH = listRowH(panel.h);
            Rect close{panel.x + panel.w * 0.35f, panel.y + panel.h - rowH - 12.f, panel.w * 0.3f, rowH};
            if (close.contains(x, y)) {
                if (playing_ && logic_.possibilities().isSolved())
                    playing_ = false;
                modal_ = Modal::None;
            }
            return;
        }
        if (modal_ == Modal::About && buttonId == SDL_BUTTON_LEFT) {
            const float rowH = listRowH(panel.h);
            Rect close{panel.x + panel.w * 0.35f, panel.y + panel.h - rowH - 12.f, panel.w * 0.3f, rowH};
            if (close.contains(x, y))
                modal_ = Modal::None;
            return;
        }
        if (modal_ == Modal::Rules && buttonId == SDL_BUTTON_LEFT) {
            const float rowH = listRowH(panel.h);
            Rect close{panel.x + panel.w * 0.35f, panel.y + panel.h - rowH - 12.f, panel.w * 0.3f, rowH};
            if (close.contains(x, y)) {
                dragRulesScroll_ = false;
                modal_ = Modal::None;
                return;
            }
            const float maxScroll = std::max(0.f, rulesContent_ - rulesListH_);
            if (maxScroll > 0.f && rulesTrack_.contains(x, y)) {
                const float thumbH = std::max(28.f, rulesListH_ * rulesListH_ / std::max(rulesContent_, 1.f));
                if (rulesThumb_.contains(x, y)) {
                    dragRulesScroll_ = true;
                    dragRulesOffset_ = y - rulesThumb_.y;
                } else {
                    const float ratio = std::clamp((y - rulesListTop_ - thumbH * 0.5f) / std::max(1.f, rulesListH_ - thumbH), 0.f, 1.f);
                    rulesScroll_ = ratio * maxScroll;
                }
                return;
            }
            return;
        }
        if (modal_ == Modal::Load && buttonId == SDL_BUTTON_LEFT) {
            const float rowH = listRowH(panel.h);
            const float titleY = panel.h * 0.02f;
            const float listTop = panel.y + titleY + static_cast<float>(dialogTitle(panel)) + 18.f;
            const float listH = panel.h - (listTop - panel.y) - rowH * 2.4f - 16.f;
            const float maxScroll = loadMaxScroll(panel.h, static_cast<int>(saves_.size()));
            for (int i = 0; i < static_cast<int>(saves_.size()); ++i) {
                const float rowY = listTop + i * rowH - loadScroll_;
                Rect row{panel.x + 20, rowY, panel.w - (maxScroll > 0.f ? 44.f : 40.f), rowH - 6.f};
                if (row.contains(x, y) && rowY + rowH - 4.f > listTop && rowY < listTop + listH) {
                    saveIndex_ = i;
                    loadSelected();
                    return;
                }
            }
            if (Rect{panel.x + 20, panel.y + panel.h - rowH * 2.3f, panel.w - 40, rowH - 4.f}.contains(x, y)) {
                importSaveFile();
                return;
            }
            Rect close{panel.x + panel.w * 0.35f, panel.y + panel.h - rowH - 8.f, panel.w * 0.3f, rowH - 4.f};
            if (close.contains(x, y))
                modal_ = Modal::None;
            return;
        }
        if (modal_ == Modal::PickSet && buttonId == SDL_BUTTON_LEFT) {
            std::vector<std::string> ids = {"digits", "letters", "roman", "dice", "colors", "circles", "triangles", "diamonds", "operators", "animals", "houses", "flags", "sports", "cards", "ranks", "planets"};
            for (const auto& imported : listImportedSets())
                ids.push_back(imported.id);
            const PickerMetrics pick = pickerMetrics(panel.h);
            const float maxScroll = pickerMaxScroll(panel.h);
            pickerScroll_ = std::clamp(pickerScroll_, 0.f, maxScroll);
            const float rowW = panel.w - (maxScroll > 0.f ? 36.f : 28.f);
            const float listBottom = pick.top + panel.h - pick.top - pick.footer;
            float rowY = pick.top - pickerScroll_;
            for (const auto& id : ids) {
                bool used = false;
                for (int i = 0; i < 6; ++i) {
                    const std::string& current = playing_ ? sets_[i] : settings_.rowSets[i];
                    if (i != pickRow_ && current == id)
                        used = true;
                }
                Rect row{panel.x + 16, panel.y + rowY, rowW, pick.row};
                if (!used && row.contains(x, y) && rowY + pick.row > pick.top && rowY < listBottom) {
                    if (playing_)
                        sets_[pickRow_] = id;
                    settings_.rowSets[pickRow_] = id;
                    settings_.save();
                    clearGlyphs();
                    modal_ = Modal::Options;
                    return;
                }
                rowY += pick.stride;
            }
            Rect back{panel.x + panel.w * 0.35f, panel.y + panel.h - pick.footer + 12.f, panel.w * 0.3f, pick.footer - 24.f};
            if (back.contains(x, y))
                modal_ = Modal::Options;
            return;
        }
        if (modal_ == Modal::Options && buttonId == SDL_BUTTON_LEFT) {
            const OptionsGeom opt = optionsGeom(panel);
            if (opt.light.contains(x, y)) settings_.display = DisplayMode::Light;
            else if (opt.dark.contains(x, y)) settings_.display = DisplayMode::Dark;
            else if (opt.follow.contains(x, y)) settings_.display = DisplayMode::System;
            else if (opt.contrast.contains(x, y)) settings_.highContrast = !settings_.highContrast;
            else if (opt.mistake.contains(x, y)) {
                settings_.failOnMistake = !settings_.failOnMistake;
                if (settings_.failOnMistake) {
                    if (awaitingUndo_) {
                        awaitingUndo_ = false;
                        modal_ = Modal::Lose;
                    }
                } else if (playing_ && !logic_.possibilities().isValid(logic_.solved())) {
                    awaitingUndo_ = true;
                }
            }
            else if (opt.full.contains(x, y)) {
                settings_.fullscreen = !settings_.fullscreen;
                applyDisplayNow();
            } else if (opt.importFolder.contains(x, y)) {
                const std::wstring folder = pickFolder();
                std::string error;
                if (!folder.empty()) {
                    const std::string id = importSetFromFolder(folder, error);
                    if (id.empty()) message(error);
                    else message("Imported " + setLabel(id) + ".");
                }
            } else if (opt.importZip.contains(x, y)) {
                const std::wstring zip = pickZip();
                std::string error;
                if (!zip.empty()) {
                    const std::string id = importSetFromZip(zip, error);
                    if (id.empty()) message(error);
                    else message("Imported " + setLabel(id) + ".");
                }
            } else if (opt.close.contains(x, y)) {
                settings_.save();
                modal_ = Modal::None;
                lastTick_ = SDL_GetTicks();
                return;
            } else {
                for (int i = 0; i < 6; ++i) {
                    if (opt.rows[i].contains(x, y)) {
                        pickRow_ = i;
                        pickerScroll_ = 0;
                        modal_ = Modal::PickSet;
                        return;
                    }
                }
            }
            clearGlyphs();
            for (auto& [_, texture] : texts_)
                SDL_DestroyTexture(texture);
            texts_.clear();
            settings_.save();
            return;
        }
        return;
    }

    if (!playing_) {
        int rw = 0, rh = 0;
        SDL_GetRendererOutputSize(renderer_, &rw, &rh);
        const MenuGeom menu = menuGeom(rw, rh);
        float by = menu.buttonsY;
        for (int i = 0; i < 7; ++i) {
            if (Rect{menu.x, by, menu.bw, menu.bh}.contains(x, y) && buttonId == SDL_BUTTON_LEFT) {
                if (i == 0) startNew();
                else if (i == 1) { saves_ = listSaves(); loadScroll_ = 0; modal_ = Modal::Load; }
                else if (i == 2) { scores_ = loadScores(); scoreHighlight_ = -1; scoresScroll_ = 0; playing_ = false; modal_ = Modal::Scores; }
                else if (i == 3) { rulesScroll_ = 0; modal_ = Modal::Rules; }
                else if (i == 4) modal_ = Modal::Options;
                else if (i == 5) modal_ = Modal::About;
                else quit_ = true;
                return;
            }
            by += menu.bh + menu.gap;
        }
        return;
    }

    if (buttonId == SDL_BUTTON_LEFT) {
        const char* labelsOn[] = {"Undo", "Pause", "Switch", "Save", "Options", "Help", "Exit"};
        const char* labelsOff[] = {"Pause", "Switch", "Save", "Options", "Help", "Exit"};
        for (int i = 0; i < layout_.buttonCount; ++i) {
            if (!layout_.buttons[i].contains(x, y))
                continue;
            const std::string label = layout_.undoOn ? labelsOn[i] : labelsOff[i];
            if (label == "Undo") doUndo();
            else if (label == "Pause") modal_ = Modal::Pause;
            else if (label == "Switch") logic_.toggleShowHidden();
            else if (label == "Save") modal_ = Modal::SaveChoice;
            else if (label == "Options") modal_ = Modal::Options;
            else if (label == "Help") { rulesScroll_ = 0; modal_ = Modal::Rules; }
            else if (label == "Exit") { playing_ = false; modal_ = Modal::None; }
            return;
        }
        clickBoard(x, y, buttonId);
    } else if (buttonId == SDL_BUTTON_RIGHT) {
        clickBoard(x, y, buttonId);
        clickHints(x, y, buttonId);
    }
}

void App::tick() {
    const Uint32 now = SDL_GetTicks();
    if (playing_ && modal_ == Modal::None)
        logic_.addElapsedMs(static_cast<int>(now - lastTick_));
    lastTick_ = now;
}

void App::onEvent(const SDL_Event& event) {
    if (event.type == SDL_QUIT)
        quit_ = true;
    else if (event.type == SDL_WINDOWEVENT) {
        if (event.window.event == SDL_WINDOWEVENT_MOVED || event.window.event == SDL_WINDOWEVENT_RESIZED ||
            event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
            rememberWindow();
        if (event.window.event == SDL_WINDOWEVENT_RESIZED || event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
            clearGlyphs();
            for (auto& [_, texture] : texts_)
                SDL_DestroyTexture(texture);
            texts_.clear();
        }
    } else if (event.type == SDL_RENDER_TARGETS_RESET || event.type == SDL_RENDER_DEVICE_RESET) {
        // A large resize resets the Direct3D device. Render-target glyphs come back blank
        // and must be painted again. Textures created from surfaces are rebuilt with them.
        clearGlyphs();
        for (auto& [_, texture] : texts_)
            SDL_DestroyTexture(texture);
        texts_.clear();
        loadBackground();
    } else if (event.type == SDL_KEYDOWN) {
        if (event.key.keysym.sym == SDLK_F11)
            toggleFullscreen();
        else if (modal_ == Modal::Pause)
            modal_ = Modal::None, lastTick_ = SDL_GetTicks();
        else if (modal_ == Modal::Name || modal_ == Modal::SaveName) {
            if (event.key.keysym.sym == SDLK_BACKSPACE && !typing_.empty()) {
                while (!typing_.empty() && (static_cast<unsigned char>(typing_.back()) & 0xC0) == 0x80)
                    typing_.pop_back();
                if (!typing_.empty())
                    typing_.pop_back();
            }
            else if (event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER) {
                SDL_StopTextInput();
                if (modal_ == Modal::Name) commitName();
                else commitSave();
            } else if (event.key.keysym.sym == SDLK_ESCAPE) {
                SDL_StopTextInput();
                modal_ = Modal::None;
            }
        } else if (event.key.keysym.sym == SDLK_ESCAPE) {
            if (modal_ != Modal::None) {
                dragRulesScroll_ = false;
                modal_ = Modal::None;
                lastTick_ = SDL_GetTicks();
            } else if (playing_) playing_ = false;
            else quit_ = true;
        } else if (event.key.keysym.sym == SDLK_z && (event.key.keysym.mod & KMOD_CTRL))
            doUndo();
        else if (event.key.keysym.sym == SDLK_LEFT)
            doUndo();
    } else if (event.type == SDL_TEXTINPUT) {
        if ((modal_ == Modal::Name || modal_ == Modal::SaveName) && typing_.size() < 24)
            typing_ += event.text.text;
    } else if (event.type == SDL_MOUSEMOTION) {
        toPixel(event.motion.x, event.motion.y, mouseX_, mouseY_);
        hoverCol_ = hoverRow_ = hoverSub_ = -1;
        hoverHoriz_ = hoverVert_ = -1;
        if (playing_ && modal_ == Modal::None) {
            const float tile = (layout_.board.w - 5.f * layout_.gap) / 6.f;
            if (layout_.board.contains(mouseX_, mouseY_)) {
                const float lx = mouseX_ - layout_.board.x;
                const float ly = mouseY_ - layout_.board.y;
                const int col = static_cast<int>(lx / (tile + layout_.gap));
                const int row = static_cast<int>(ly / (tile + layout_.gap));
                const float cx = lx - col * (tile + layout_.gap);
                const float cy = ly - row * (tile + layout_.gap);
                if (col >= 0 && row >= 0 && col < 6 && row < 6 && cx < tile && cy < tile) {
                    hoverCol_ = col;
                    hoverRow_ = row;
                    const float sy = cy - tile / 6.f;
                    if (sy >= 0 && sy < (tile / 3.f) * 2.f) {
                        const int sc = static_cast<int>(cx / (tile / 3.f));
                        const int sr = static_cast<int>(sy / (tile / 3.f));
                        if (sc >= 0 && sc < 3 && sr >= 0 && sr < 2)
                            hoverSub_ = sr * 3 + sc + 1;
                    }
                }
            }
            const float cellW = tile * 3.f;
            const float strideX = cellW + layout_.gap;
            const float strideY = tile + layout_.gap;
            if (layout_.horiz.contains(mouseX_, mouseY_)) {
                const int col = static_cast<int>((mouseX_ - layout_.horiz.x) / strideX);
                const int row = static_cast<int>((mouseY_ - layout_.horiz.y) / strideY);
                if (col >= 0 && row >= 0 && col < 3 && row < 8 &&
                    (mouseX_ - layout_.horiz.x) - col * strideX < cellW &&
                    (mouseY_ - layout_.horiz.y) - row * strideY < tile) {
                    const int index = row * 3 + col;
                    if (index >= 0 && index < static_cast<int>(logic_.horizontal().size()) &&
                        logic_.horizontal()[static_cast<size_t>(index)].hidden == logic_.showHidden())
                        hoverHoriz_ = index;
                }
            }
            if (layout_.vert.contains(mouseX_, mouseY_)) {
                const float stride = tile + layout_.gap;
                const int ordinal = static_cast<int>((mouseX_ - layout_.vert.x) / stride);
                if (ordinal >= 0 &&
                    (mouseX_ - layout_.vert.x) - ordinal * stride < tile &&
                    mouseY_ - layout_.vert.y < tile * 2.f) {
                    if (ordinal >= 0 && ordinal < static_cast<int>(logic_.vertical().size()) &&
                        logic_.vertical()[static_cast<size_t>(ordinal)].hidden == logic_.showHidden())
                        hoverVert_ = ordinal;
                }
            }
        }
        if (dragVolume_ && modal_ == Modal::Options) {
            int rw = 0, rh = 0;
            SDL_GetRendererOutputSize(renderer_, &rw, &rh);
            const Rect panel = panelFor(Modal::Options, rw, rh);
            const OptionsGeom opt = optionsGeom(panel);
            const float t = std::clamp((mouseX_ - opt.volume.x) / opt.volume.w, 0.f, 1.f);
            settings_.volume = static_cast<int>(t * 100);
            sfxSetVolume(settings_.volume);
        }
        if (dragRulesScroll_ && modal_ == Modal::Rules) {
            const float maxScroll = std::max(0.f, rulesContent_ - rulesListH_);
            if (maxScroll > 0.f) {
                const float thumbH = std::max(28.f, rulesListH_ * rulesListH_ / std::max(rulesContent_, 1.f));
                const float trackTravel = std::max(1.f, rulesListH_ - thumbH);
                const float thumbTop = std::clamp(mouseY_ - dragRulesOffset_, rulesListTop_, rulesListTop_ + trackTravel);
                rulesScroll_ = ((thumbTop - rulesListTop_) / trackTravel) * maxScroll;
            }
        }
    } else if (event.type == SDL_MOUSEBUTTONDOWN) {
        float x, y;
        toPixel(event.button.x, event.button.y, x, y);
        if (modal_ == Modal::Options && event.button.button == SDL_BUTTON_LEFT) {
            int rw = 0, rh = 0;
            SDL_GetRendererOutputSize(renderer_, &rw, &rh);
            const Rect panel = panelFor(Modal::Options, rw, rh);
            const OptionsGeom opt = optionsGeom(panel);
            if (opt.volumeHit.contains(x, y)) {
                dragVolume_ = true;
                settings_.volume = static_cast<int>(std::clamp((x - opt.volume.x) / opt.volume.w, 0.f, 1.f) * 100);
                sfxSetVolume(settings_.volume);
                settings_.save();
                return;
            }
        }
        click(x, y, event.button.button);
    } else if (event.type == SDL_MOUSEBUTTONUP) {
        if (dragVolume_)
            settings_.save();
        dragVolume_ = false;
        dragRulesScroll_ = false;
    }
    else if (event.type == SDL_MOUSEWHEEL) {
        if (modal_ == Modal::Rules) {
            const float maxScroll = std::max(0.f, rulesContent_ - rulesListH_);
            rulesScroll_ = std::clamp(rulesScroll_ - event.wheel.y * 36.f, 0.f, maxScroll);
        }
        else if (modal_ == Modal::Scores) {
            int rw = 0, rh = 0;
            SDL_GetRendererOutputSize(renderer_, &rw, &rh);
            const Rect panel = panelFor(Modal::Scores, rw, rh);
            scoresScroll_ = std::clamp(scoresScroll_ - event.wheel.y * listRowH(panel.h), 0.f, scoresMaxScroll(panel.h));
        } else if (modal_ == Modal::Load) {
            int rw = 0, rh = 0;
            SDL_GetRendererOutputSize(renderer_, &rw, &rh);
            const Rect panel = panelFor(Modal::Load, rw, rh);
            loadScroll_ = std::clamp(loadScroll_ - event.wheel.y * listRowH(panel.h), 0.f, loadMaxScroll(panel.h, static_cast<int>(saves_.size())));
        } else if (modal_ == Modal::PickSet) {
            int rw = 0, rh = 0;
            SDL_GetRendererOutputSize(renderer_, &rw, &rh);
            const float panelH = rh * 0.76f;
            pickerScroll_ = std::clamp(pickerScroll_ - event.wheel.y * pickerMetrics(panelH).stride, 0.f, pickerMaxScroll(panelH));
        }
    } else if (event.type == SDL_SYSWMEVENT && event.syswm.msg &&
               event.syswm.msg->subsystem == SDL_SYSWM_WINDOWS) {
        const auto& win = event.syswm.msg->msg.win;
        if (win.msg == WM_SETTINGCHANGE && win.lParam &&
            wcscmp(reinterpret_cast<const wchar_t*>(win.lParam), L"ImmersiveColorSet") == 0 &&
            settings_.display == DisplayMode::System) {
            clearGlyphs();
            for (auto& [_, texture] : texts_)
                SDL_DestroyTexture(texture);
            texts_.clear();
        }
    }
}

bool App::init() {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_EVENTS) != 0)
        return false;
    if (TTF_Init() != 0)
        return false;
    settings_.load();
    for (int i = 0; i < 6; ++i)
        if (!knownSet(settings_.rowSets[i]))
            settings_.rowSets[i] = kDefaults[i];
    int x = settings_.windowX;
    int y = settings_.windowY;
    int w = settings_.windowW;
    int h = settings_.windowH;
    // First launch uses centered defaults; afterwards keep multi-monitor coords
    // (including negative X/Y) but clamp if the display layout changed.
    if (x == -1 && y == -1) {
        x = SDL_WINDOWPOS_CENTERED;
        y = SDL_WINDOWPOS_CENTERED;
    } else {
        clampWindowPlacement(x, y, w, h);
    }
    window_ = SDL_CreateWindow("Einstein Puzzle", x, y, w, h,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window_)
        return false;
    setWindowIcon(window_);
    SDL_SetWindowMinimumSize(window_, 960, 720);
    if (x != SDL_WINDOWPOS_CENTERED && y != SDL_WINDOWPOS_CENTERED)
        SDL_SetWindowPosition(window_, x, y);
    SDL_SetWindowSize(window_, w, h);
    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer_)
        renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer_)
        return false;
    SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    if (settings_.fullscreen)
        SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP);
    SDL_EventState(SDL_SYSWMEVENT, SDL_ENABLE);

    HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(10));
    if (resource) {
        HGLOBAL loaded = LoadResource(nullptr, resource);
        const DWORD size = SizeofResource(nullptr, resource);
        void* bytes = LockResource(loaded);
        fontBytes_.assign(static_cast<unsigned char*>(bytes), static_cast<unsigned char*>(bytes) + size);
    }
    if (fontBytes_.empty()) {
        const std::string file = readFileFont();
        fontBytes_.assign(file.begin(), file.end());
    }
    if (fontBytes_.empty() || !fontAt(32))
        return false;
    loadBackground();
    sfxStart(settings_.volume);
    lastTick_ = SDL_GetTicks();
    return true;
}

std::string readFileFont() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring dir(path);
    const auto slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos)
        dir.resize(slash);
    const std::wstring candidates[] = {
        dir + L"\\SourceSans3-Regular.otf",
        L"C:\\repos\\einstein\\third_party\\SourceSans3-Regular.otf",
    };
    for (const auto& candidate : candidates) {
        std::ifstream in(candidate, std::ios::binary);
        if (!in)
            continue;
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }
    return {};
}

void App::shutdown() {
    sfxStop();
    rememberWindow();
    settings_.save();
    clearGlyphs();
    for (auto& [_, texture] : texts_)
        SDL_DestroyTexture(texture);
    for (auto& [_, font] : fonts_)
        if (font)
            TTF_CloseFont(font);
    if (background_) {
        SDL_DestroyTexture(background_);
        background_ = nullptr;
    }
    if (renderer_)
        SDL_DestroyRenderer(renderer_);
    if (window_)
        SDL_DestroyWindow(window_);
    TTF_Quit();
    SDL_Quit();
}

void App::loop() {
    while (!quit_) {
        SDL_Event event;
        while (SDL_PollEvent(&event))
            onEvent(event);
        tick();
        draw();
    }
}

int App::run() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (!init()) {
        MessageBoxW(nullptr, L"Einstein Puzzle could not start. SDL or the font failed to load.", L"Einstein Puzzle", MB_OK | MB_ICONERROR);
        shutdown();
        CoUninitialize();
        return 1;
    }
    loop();
    shutdown();
    CoUninitialize();
    return 0;
}

} // namespace

int runEinstein(int, char**) {
    App app;
    return app.run();
}
