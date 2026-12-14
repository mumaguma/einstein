// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#pragma once

#include <string>
#include <vector>

enum class DisplayMode { Light, Dark, System };

struct Settings {
    bool fullscreen = false;
    int volume = 20;
    bool failOnMistake = true;
    bool highContrast = false;
    DisplayMode display = DisplayMode::System;
    std::string rowSets[6] = {"digits", "letters", "roman", "dice", "colors", "operators"};
    int windowX = -1;
    int windowY = -1;
    int windowW = 1280;
    int windowH = 800;

    void load();
    void save() const;
};

struct ScoreEntry {
    std::string name;
    int seconds = 0;
};

std::vector<ScoreEntry> loadScores();
void saveScores(const std::vector<ScoreEntry>& scores);
int insertScore(std::vector<ScoreEntry>& scores, const std::string& name, int seconds);

struct SaveInfo {
    std::string id;
    std::string title;
};

std::vector<SaveInfo> listSaves();
bool writeSave(const std::string& title, const std::string& body, std::string& error);
bool readSave(const std::string& id, std::string& body, std::string& error);
bool deleteSave(const std::string& id);
bool readBoundedSave(const std::wstring& path, std::string& body, std::string& error);
bool writeTextFile(const std::wstring& path, const std::string& body, std::string& error);

struct ImportedSet {
    std::string id;
    std::string name;
};

std::vector<ImportedSet> listImportedSets();
std::string importSetFromFolder(const std::wstring& folder, std::string& error);
std::string importSetFromZip(const std::wstring& zip, std::string& error);
bool removeImportedSet(const std::string& id, std::string& error);
bool importedSetExists(const std::string& id);
std::wstring importedPngPath(const std::string& id, int symbol);

bool systemUsesLightTheme();
std::wstring pickFolder();
std::wstring pickZip();
std::wstring pickOpenSave();
std::wstring pickSaveGame();

std::wstring appDataPath();
std::string wideToUtf8(const std::wstring& text);
std::wstring utf8ToWide(const std::string& text);
