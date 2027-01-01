#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

int wmain(int argc, wchar_t** argv) {
    // Refuse to touch anything except the synthetic fixture files, even if launched accidentally.
    if (argc < 3) return 2;
    const std::wstring command = argv[1];
    const fs::path target = argv[2];
    fs::path root;
    if (command == L"weapons" && argc == 4 && std::wstring(argv[3]) == L"Ghost") root = target;
    else if (command == L"skin" && argc == 5 && target.parent_path().filename() == L"skins"
        && target.filename() == L"A.weapon" && std::wstring(argv[3]) == L"A" && std::wstring(argv[4]) == L"LevelA")
        root = target.parent_path().parent_path();
    else return 2;
    std::error_code ec;
    if (!root.filename().wstring().starts_with(L"valengine-loadout-fixture-")
        || !fs::equivalent(root.parent_path(), fs::temp_directory_path(), ec) || ec)
        return 2;
    std::ifstream config(root / L"fixture-mode.txt");
    std::string mode;
    if (!(config >> mode) || (mode != "old" && mode != "current" && mode != "fail" && mode != "no-output")) return 2;
    std::ofstream trace(root / L"commands.txt", std::ios::app);
    trace << (command == L"weapons" ? "weapons" : "skin") << '\n';
    trace.close();
    if (!trace) return 2;
    if (mode == "no-output") return 0;
    if (mode == "fail") return 1;
    const fs::path output = command == L"weapons" ? root / L"Ghost.weapon" : target;
    std::ofstream data(output, std::ios::binary);
    data << (command == L"weapons" ? "TRAm" : "TRAt");
    data.close();
    std::ofstream version(fs::path(output.wstring() + L".version"));
    version << (mode == "old" ? 1 : 999999);
    version.close();
    return data && version ? 0 : 2;
}
