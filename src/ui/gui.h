#pragma once
#include <windows.h>

namespace mc {

// Runs the Win32 GUI. Returns process exit code.
// startHidden: open straight into the system tray (used by auto start with Windows).
// autoStartEngine: start mic processing immediately on launch.
int runGui(HINSTANCE hInstance, int nCmdShow, bool startHidden = false, bool autoStartEngine = false);

} // namespace mc
