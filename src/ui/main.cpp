// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 mumaguma (https://github.com/mumaguma/einstein)

#include "app.hpp"

#include <windows.h>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return runEinstein(__argc, __argv);
}
