// The ValEngine.exe the player opens. It opens the game, which has the same name, from its own folder, "play", so that building and testing never
// touch the one being played. play/next is a new version, left ready by the update button of the game or by tools/dev.ps1 publish: it goes in here, when
// the game is not open, and the one before comes back if it does not open.
//   "ValEngine.exe" [map] [wait]     wait: the update button of the game, which is closing
#include "update/install.h"
#include "app/locale.h"
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

static bool inUse(const fs::path& exe) {
    const HANDLE f = CreateFileW(exe.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return f == INVALID_HANDLE_VALUE && GetLastError() != ERROR_FILE_NOT_FOUND && GetLastError() != ERROR_PATH_NOT_FOUND;
}

static void installNext(const fs::path& root, bool wait) {
    std::error_code e;
    if (!fs::exists(root / L"play" / L"next", e)) return;
    for (int i = 0; inUse(root / L"play" / L"ValEngine.exe"); ++i) {
        if (!wait || i == 80) return;
        Sleep(250);
    }
    update::install(root);
}

// The process of the game, or null.
static HANDLE open(const fs::path& game, const fs::path& root, const std::wstring& map) {
    std::wstring command = L"\"" + game.wstring() + L"\" --map \"" + (root / L"data" / (map + L".map")).wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    AllowSetForegroundWindow(ASFW_ANY);  // the game comes to the front, as this one would
    if (!CreateProcessW(game.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, root.c_str(), &si, &pi)) return nullptr;
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

// A new version has to open once. False: it ended, with an error, before that.
static bool opens(HANDLE game, const fs::path& root) {
    while (game && update::isOnTrial(root)) {
        if (WaitForSingleObject(game, 200) == WAIT_TIMEOUT) continue;
        DWORD code = 1;
        GetExitCodeProcess(game, &code);
        return code == 0 || !update::isOnTrial(root);
    }
    return game != nullptr;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    fs::path root = fs::path(self).parent_path();
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const std::wstring map = argc > 1 ? argv[1] : L"Menu";  // no map: the main menu
    const bool wait = argc > 2 && std::wstring(argv[2]) == L"wait";
    LocalFree(argv);

    // in the project folder, local/play-folder.txt says where the game is played: this one only opens that one
    std::error_code e;
    std::string player;
    std::getline(std::ifstream(root / L"local" / L"play-folder.txt"), player);
    while (!player.empty() && strchr(" \t\r", player.back())) player.pop_back();
    if (!player.empty() && fs::exists(fs::path(player) / L"play", e)) root = player;

    installNext(root, wait);
    fs::path game = root / L"play" / L"ValEngine.exe";
    if (!fs::exists(game, e)) game = root / L"build" / L"Release" / L"ValEngine.exe";
    loc::apply(loc::readPreference((fs::exists(game, e) ? game.parent_path() : root / L"play") / L"settings.ini"));
    if (!fs::exists(game, e)) {
        MessageBoxW(nullptr, loc::wide(loc::tr("The rest of the game is not next to this file.\n\nExtract the whole .zip to a folder and open \"ValEngine\" from there.")).c_str(),
            L"ValEngine", MB_ICONINFORMATION);
        return 1;
    }
    HANDLE process = open(game, root, map);
    if (update::isOnTrial(root) && !opens(process, root)) {
        if (process) CloseHandle(process);
        update::goBack(root);  // and the game says it
        process = open(game, root, map);
    }
    if (!process) {
        const DWORD error = GetLastError();
        const std::wstring text = loc::wide(loc::tr("Windows did not open the game (error ")) + std::to_wstring(error) + L"):\n\n" + game.wstring();
        MessageBoxW(nullptr, text.c_str(), L"ValEngine", MB_ICONERROR);
        return 1;
    }
    CloseHandle(process);
    return 0;
}
