// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "platform.hpp"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace {

std::wstring join(const std::wstring& a, const std::wstring& b) {
    if (a.empty())
        return b;
    if (a.back() == L'\\' || a.back() == L'/')
        return a + b;
    return a + L'\\' + b;
}

void ensureDir(const std::wstring& path) {
    std::error_code ec;
    fs::create_directories(path, ec);
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t'))
        ++i;
    return s.substr(i);
}

std::string readAll(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeAll(const std::wstring& path, const std::string& body) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << body;
}

std::string slug(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
            out.push_back(static_cast<char>(c));
        else if (c >= 'A' && c <= 'Z')
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        else if (c == ' ' || c == '-' || c == '_')
            out.push_back('-');
    }
    if (out.empty())
        out = "set";
    return out;
}

bool validPng(const std::wstring& path, std::string& error) {
    int w = 0, h = 0, n = 0;
    const std::string utf = wideToUtf8(path);
    stbi_uc* pixels = stbi_load(utf.c_str(), &w, &h, &n, 4);
    if (!pixels) {
        error = "Could not read " + utf + ".";
        return false;
    }
    stbi_image_free(pixels);
    if (w != h) {
        error = utf + " must be square.";
        return false;
    }
    if (w < 128 || w > 1024) {
        error = utf + " must be between 128 and 1024 pixels.";
        return false;
    }
    return true;
}

std::wstring setsRoot() { return join(appDataPath(), L"sets"); }
std::wstring savesRoot() { return join(appDataPath(), L"saves"); }

enum class PickKind { Folder, Zip, OpenSave, SaveGame };

std::wstring pickDialog(PickKind kind, const wchar_t* title) {
    std::wstring result;
    const bool saving = kind == PickKind::SaveGame;
    IFileDialog* dialog = nullptr;
    const HRESULT created = saving
        ? CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))
        : CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));
    if (FAILED(created))
        return result;
    DWORD options = 0;
    dialog->GetOptions(&options);
    if (kind == PickKind::Folder)
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    else if (saving)
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST);
    else
        dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dialog->SetTitle(title);
    if (kind == PickKind::Zip) {
        COMDLG_FILTERSPEC spec{L"Zip archives", L"*.zip"};
        dialog->SetFileTypes(1, &spec);
    } else if (kind == PickKind::OpenSave) {
        COMDLG_FILTERSPEC spec[] = {
            {L"Einstein Puzzle saves", L"*.sav"},
            {L"All files", L"*.*"},
        };
        dialog->SetFileTypes(2, spec);
    } else if (saving) {
        COMDLG_FILTERSPEC spec{L"Einstein Puzzle saves", L"*.sav"};
        dialog->SetFileTypes(1, &spec);
        dialog->SetDefaultExtension(L"sav");
    }
    if (SUCCEEDED(dialog->Show(nullptr))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dialog->Release();
    return result;
}

bool runTar(const std::wstring& zip, const std::wstring& dest) {
    ensureDir(dest);
    std::wstring cmd = L"tar.exe -xf \"" + zip + L"\" -C \"" + dest + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(L'\0');
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, 20000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

std::wstring findSetFolder(const std::wstring& root) {
    const std::wstring direct = join(root, L"name.txt");
    if (fs::exists(direct))
        return root;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (!entry.is_directory())
            continue;
        if (fs::exists(join(entry.path().wstring(), L"name.txt")))
            return entry.path().wstring();
    }
    return {};
}

} // namespace

std::wstring appDataPath() {
    wchar_t buffer[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", buffer, MAX_PATH);
    std::wstring base = n > 0 ? std::wstring(buffer, n) : L".";
    std::wstring path = join(base, L"EinsteinPuzzle");
    ensureDir(path);
    ensureDir(join(path, L"saves"));
    ensureDir(join(path, L"sets"));
    return path;
}

std::string wideToUtf8(const std::wstring& text) {
    if (text.empty())
        return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& text) {
    if (text.empty())
        return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), n);
    return out;
}

bool systemUsesLightTheme() {
    DWORD value = 1;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return true;
    return value != 0;
}

void Settings::load() {
    std::ifstream in(join(appDataPath(), L"settings.txt"));
    if (!in)
        return;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = line.substr(0, eq);
        const std::string value = trim(line.substr(eq + 1));
        if (key == "fullscreen") fullscreen = value == "1";
        else if (key == "volume") volume = std::clamp(std::atoi(value.c_str()), 0, 100);
        else if (key == "failOnMistake") failOnMistake = value != "0";
        else if (key == "highContrast") highContrast = value == "1";
        else if (key == "display") {
            if (value == "light") display = DisplayMode::Light;
            else if (value == "dark") display = DisplayMode::Dark;
            else display = DisplayMode::System;
        } else if (key.rfind("row", 0) == 0 && key.size() == 4) {
            const int index = key[3] - '0';
            if (index >= 0 && index < 6 && !value.empty())
                rowSets[index] = value;
        } else if (key == "windowX") windowX = std::atoi(value.c_str());
        else if (key == "windowY") windowY = std::atoi(value.c_str());
        else if (key == "windowW") windowW = std::max(960, std::atoi(value.c_str()));
        else if (key == "windowH") windowH = std::max(720, std::atoi(value.c_str()));
    }
}

void Settings::save() const {
    std::ostringstream out;
    out << "fullscreen=" << (fullscreen ? 1 : 0) << "\n";
    out << "volume=" << volume << "\n";
    out << "failOnMistake=" << (failOnMistake ? 1 : 0) << "\n";
    out << "highContrast=" << (highContrast ? 1 : 0) << "\n";
    out << "display=" << (display == DisplayMode::Light ? "light" : display == DisplayMode::Dark ? "dark" : "system") << "\n";
    for (int i = 0; i < 6; ++i)
        out << "row" << i << "=" << rowSets[i] << "\n";
    out << "windowX=" << windowX << "\nwindowY=" << windowY << "\nwindowW=" << windowW << "\nwindowH=" << windowH << "\n";
    writeAll(join(appDataPath(), L"settings.txt"), out.str());
}

std::vector<ScoreEntry> loadScores() {
    std::vector<ScoreEntry> scores;
    std::ifstream in(join(appDataPath(), L"scores.txt"));
    std::string name;
    int seconds = 0;
    while (in >> seconds) {
        std::getline(in, name);
        name = trim(name);
        if (name.empty())
            name = "Anonymous";
        if (scores.size() >= 20)
            break;
        scores.push_back({name, seconds});
    }
    return scores;
}

void saveScores(const std::vector<ScoreEntry>& scores) {
    std::ostringstream out;
    for (const auto& entry : scores)
        out << entry.seconds << " " << entry.name << "\n";
    writeAll(join(appDataPath(), L"scores.txt"), out.str());
}

int insertScore(std::vector<ScoreEntry>& scores, const std::string& name, int seconds) {
    const std::string label = name.empty() ? "Anonymous" : name;
    int index = static_cast<int>(scores.size());
    for (int i = 0; i < static_cast<int>(scores.size()); ++i) {
        if (seconds < scores[static_cast<size_t>(i)].seconds) {
            index = i;
            break;
        }
    }
    if (index >= 20)
        return -1;
    scores.insert(scores.begin() + index, ScoreEntry{label, seconds});
    if (scores.size() > 20)
        scores.resize(20);
    saveScores(scores);
    return index;
}

std::vector<SaveInfo> listSaves() {
    std::vector<SaveInfo> list;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(savesRoot(), ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != L".sav")
            continue;
        SaveInfo info;
        info.id = wideToUtf8(entry.path().stem().wstring());
        info.title = info.id;
        list.push_back(info);
    }
    std::sort(list.begin(), list.end(), [](const SaveInfo& a, const SaveInfo& b) { return a.title < b.title; });
    return list;
}

bool writeSave(const std::string& title, const std::string& body, std::string& error) {
    std::string id = slug(title);
    if (id.empty() || id == "set")
        id = "game";
    const std::wstring path = join(savesRoot(), utf8ToWide(id + ".sav"));
    writeAll(path, body);
    if (!fs::exists(path)) {
        error = "The game could not be saved.";
        return false;
    }
    return true;
}

bool readBoundedSave(const std::wstring& path, std::string& body, std::string& error) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        error = "That is not a save file.";
        return false;
    }
    const auto size = fs::file_size(path, ec);
    constexpr std::uintmax_t kMaxSave = 64 * 1024;
    if (ec || size == 0 || size > kMaxSave) {
        error = "The file is empty or larger than a game save.";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    body.assign(static_cast<size_t>(size), '\0');
    in.read(body.data(), static_cast<std::streamsize>(size));
    if (!in) {
        error = "The save could not be read.";
        body.clear();
        return false;
    }
    if (body.find('\0') != std::string::npos) {
        error = "The file is not a text save.";
        body.clear();
        return false;
    }
    return true;
}

bool writeTextFile(const std::wstring& path, const std::string& body, std::string& error) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "The game could not be saved.";
        return false;
    }
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    if (!out) {
        error = "The game could not be saved.";
        return false;
    }
    return true;
}

bool readSave(const std::string& id, std::string& body, std::string& error) {
    return readBoundedSave(join(savesRoot(), utf8ToWide(id + ".sav")), body, error);
}

bool deleteSave(const std::string& id) {
    std::error_code ec;
    return fs::remove(join(savesRoot(), utf8ToWide(id + ".sav")), ec);
}

std::vector<ImportedSet> listImportedSets() {
    std::vector<ImportedSet> list;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(setsRoot(), ec)) {
        if (!entry.is_directory())
            continue;
        const std::string id = wideToUtf8(entry.path().filename().wstring());
        std::string name = trim(readAll(join(entry.path().wstring(), L"name.txt")));
        if (name.empty())
            name = id;
        list.push_back({"user:" + id, name});
    }
    std::sort(list.begin(), list.end(), [](const ImportedSet& a, const ImportedSet& b) { return a.name < b.name; });
    return list;
}

bool importedSetExists(const std::string& id) {
    if (id.rfind("user:", 0) != 0)
        return false;
    return fs::exists(join(setsRoot(), utf8ToWide(id.substr(5))));
}

std::wstring importedPngPath(const std::string& id, int symbol) {
    const std::wstring folder = join(setsRoot(), utf8ToWide(id.substr(5)));
    return join(folder, utf8ToWide(std::to_string(symbol) + ".png"));
}

std::string copyValidatedSet(const std::wstring& folder, std::string& error) {
    const std::string name = trim(readAll(join(folder, L"name.txt")));
    if (name.empty() || name.find('\n') != std::string::npos) {
        error = "name.txt must contain one name.";
        return {};
    }
    for (int i = 1; i <= 6; ++i) {
        if (!validPng(join(folder, utf8ToWide(std::to_string(i) + ".png")), error))
            return {};
    }
    std::string id = slug(name);
    std::wstring dest = join(setsRoot(), utf8ToWide(id));
    int suffix = 2;
    while (fs::exists(dest)) {
        id = slug(name) + "-" + std::to_string(suffix++);
        dest = join(setsRoot(), utf8ToWide(id));
    }
    ensureDir(dest);
    writeAll(join(dest, L"name.txt"), name + "\n");
    for (int i = 1; i <= 6; ++i) {
        const std::wstring from = join(folder, utf8ToWide(std::to_string(i) + ".png"));
        const std::wstring to = join(dest, utf8ToWide(std::to_string(i) + ".png"));
        std::error_code ec;
        fs::copy_file(from, to, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            error = "Could not copy the tile images.";
            return {};
        }
    }
    return "user:" + id;
}

std::string importSetFromFolder(const std::wstring& folder, std::string& error) {
    return copyValidatedSet(folder, error);
}

std::string importSetFromZip(const std::wstring& zip, std::string& error) {
    const std::wstring temp = join(appDataPath(), L"import-tmp");
    std::error_code ec;
    fs::remove_all(temp, ec);
    ensureDir(temp);
    if (!runTar(zip, temp)) {
        error = "The zip archive could not be opened.";
        fs::remove_all(temp, ec);
        return {};
    }
    const std::wstring folder = findSetFolder(temp);
    if (folder.empty()) {
        error = "The archive needs name.txt and 1.png through 6.png.";
        fs::remove_all(temp, ec);
        return {};
    }
    const std::string id = copyValidatedSet(folder, error);
    fs::remove_all(temp, ec);
    return id;
}

bool removeImportedSet(const std::string& id, std::string& error) {
    if (!importedSetExists(id)) {
        error = "That set is not an imported set.";
        return false;
    }
    std::error_code ec;
    fs::remove_all(join(setsRoot(), utf8ToWide(id.substr(5))), ec);
    if (ec) {
        error = "The set could not be removed.";
        return false;
    }
    return true;
}

std::wstring pickFolder() { return pickDialog(PickKind::Folder, L"Import a tile set folder"); }
std::wstring pickZip() { return pickDialog(PickKind::Zip, L"Import a tile set zip"); }
std::wstring pickOpenSave() { return pickDialog(PickKind::OpenSave, L"Import a saved game"); }
std::wstring pickSaveGame() { return pickDialog(PickKind::SaveGame, L"Save this game to a file"); }
