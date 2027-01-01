#include "game/weapons/skins.h"
#include "app/locale.h"
#include <cstring>
#include <fstream>
#include <utility>
#include <windows.h>

namespace fs = std::filesystem;

GameReader::GameReader(fs::path cache, const wchar_t* log) : cache_(std::move(cache)), log_(cache_ / log) {
    wchar_t p[MAX_PATH];
    GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::error_code e;
    for (fs::path d = fs::path(p).parent_path(); exe_.empty(); d = d.parent_path()) {
        for (const wchar_t* r : {L"extractor/extractor.exe", L"tools/extractor/bin/Release/net10.0/extractor.exe"})
            if (exe_.empty() && fs::exists(d / r, e)) exe_ = d / r;
        if (d == d.parent_path()) break;
    }
}

GameReader::~GameReader() { stop(); }

// only the extractor this app started
void GameReader::stop() {
    if (process_) {
        TerminateProcess(process_, 1);
        CloseHandle(process_);
        process_ = nullptr;
    }
}

bool GameReader::init(const std::vector<std::string>& args) {
    if (process_ || exe_.empty()) return false;
    std::wstring cmd = L"\"" + exe_.wstring() + L"\"";
    for (const auto& a : args) {
        if (a.find('"') != std::string::npos) return false;
        cmd += L" \"" + fs::path(std::u8string(a.begin(), a.end())).wstring() + L"\"";
    }
    SECURITY_ATTRIBUTES s{sizeof s, nullptr, TRUE};
    HANDLE f = CreateFileW(log_.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &s, CREATE_ALWAYS, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = f;
    PROCESS_INFORMATION pi{};
    const BOOL ok = CreateProcessW(exe_.c_str(), cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, nullptr, &si, &pi);
    CloseHandle(f);
    if (!ok) return false;
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    lines_.clear();
    result_ = 0;
    return true;
}

// The log file keeps the extractor's full messages. The screen shows the step and, from the detail, only game names and paths;
// the notices stay in the file.
static const std::pair<const char*, const char*> kSteps[] = { {"Opening the game packages", "Opening the game packages"},
    {"Check the .env file", "Check the key and the mappings in the .env file"},
    {"Moving water", "Moving water"}, {"Charm animation this skin does not have", "Charm animation this skin does not have"},
    {"Animation read", "Animation read"}, {"Weapon ready", "Weapon ready"}, {"Weapon bullets", "Weapon bullets"},
    {"Init bank read", "Init bank read"}, {"Bot ready", "Bot ready"}, {"Glows read", "Glows read"},
    {"Hitboxes read", "Hitboxes read"}, {"Action layer", "Action layer"}, {"Skin layers", "Skin layers"},
    {"Permanent effect loop", "Permanent effect loop"}, {"Kill flash", "Kill flash"},
    {"Collision and spawns", "Collision and spawns"}, {"Distance curve", "Distance curve"}, {"Sight effect", "Sight effect"},
    {"Effect hidden while aiming", "Effect hidden while aiming"}, {"Effect spawned by script", "Effect spawned by script"},
    {"Effects read", "Effects read"}, {"Grip", "Grip"}, {"Weapon attachment", "Weapon attachment"},
    {"Heats up while firing", "Heats up while firing"}, {"Skin states", "Skin states"},
    {"FAILED to read the lighting", "FAILED to read the lighting"},
    {"FAILED to read the sublevel", "FAILED to read the sublevel"}, {"Left out", "Left out"}, {"Impacts ready", "Impacts ready"},
    {"Reading the map lighting", "Reading the map lighting"}, {"Reading the fog", "Reading the fog"},
    {"Reading the color grading", "Reading the color grading"}, {"Reading the scenery", "Reading the scenery"},
    {"Reading materials and textures", "Reading materials and textures"}, {"Reading the reflections", "Reading the reflections"},
    {"Reading the sun", "Reading the sun"}, {"Skin list ready", "Skin list ready"}, {"Map ready", "Map ready"},
    {"Audio markers", "Audio markers"}, {"Action material", "Action material"}, {"Weapon material", "Weapon material"},
    {"Random material on equip and kill", "Random material on equip and kill"},
    {"Material changed by script", "Material changed by script"}, {"Music meter", "Music meter"},
    {"Animated sight", "Animated sight"}, {"Model read", "Model read"}, {"Change with kills", "Change with kills"},
    {"Music read", "Music read"}, {"Running number", "Running number"}, {"Weapon numbers read", "Weapon numbers read"},
    {"Bone matched to the model", "Bone matched to the model"}, {"Packages open", "Packages open"},
    {"Extra part attached to", "Extra part attached to"}, {"Part read", "Part read"}, {"Spinning part", "Spinning part"},
    {"Part shown only with ", "Part shown only with "}, {"Part shown only during an action", "Part shown only during an action"},
    {"Loose part", "Loose part"}, {"Skin character", "Skin character"}, {"Reticle read", "Reticle read"},
    {"Animation pace", "Animation pace"}, {"Kill sound", "Kill sound"}, {"Effect sound", "Effect sound"},
    {"Sound read", "Sound read"}, {"Looping sound", "Looping sound"}, {"Contact shadows", "Contact shadows"},
    {"State sounds", "State sounds"}, {"Sublevel of another mode, not read", "Sublevel of another mode, not read"},
    {"Surfaces", "Surfaces"}, {"Light textures", "Light textures"},
    {"Material change during an action", "Material change during an action"},
    {"Variant stored on the player", "Variant stored on the player"}, {"Skin voice", "Skin voice"}};

std::string screenLogLine(const std::string& l) {
    const size_t f = l.find("] ");
    if (l.empty() || l[0] != '[' || f == l.npos) return {};
    const std::string moment = l.substr(0, f + 2), r = l.substr(f + 2);
    std::string best, at;
    for (const auto& [a, b] : kSteps)
        if (r.starts_with(a) && std::strlen(a) > best.size()) {
            best = a;
            at = loc::tr(b);
        }
    if (best.empty()) return {};
    std::string d = r.substr(best.size());
    if (d.starts_with(": ")) d = d.substr(2);
    d = d.substr(0, d.find_first_of(" ,:;"));
    const bool name = d.size() > 4 && (d.find('_') != d.npos || d.find('/') != d.npos);
    return moment + at + (name ? ": " + d : "");
}

void GameReader::readLog() {
    std::ifstream f(log_.c_str());
    lines_.clear();
    for (std::string l; std::getline(f, l);)
        if (!l.empty()) lines_.push_back(l);
}

int GameReader::check() {
    if (!process_) return -1;
    readLog();
    if (WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return 0;
    DWORD c = 1;
    GetExitCodeProcess(process_, &c);
    CloseHandle(process_);
    process_ = nullptr;
    readLog();
    return result_ = c == 0 ? 1 : 2;
}

// The first line of an exception says what went wrong, and the others where. Without one, the last thing it said.
std::string GameReader::failure() const {
    std::string r;
    if (!lines_.empty()) {
        const std::string& l = lines_.back();
        r = l.substr(l.starts_with("[") && l.find("] ") != l.npos ? l.find("] ") + 2 : 0);
    }
    for (const std::string& l : lines_)
        if (l.starts_with("Unhandled exception.") && l.find(": ") != l.npos) r = l.substr(l.find(": ") + 2);
    return r;
}

bool progress(const std::vector<std::string>& log, Progress& a) {
    for (size_t i = log.size(); i--;) {
        Progress n;
        int reads = 0;
        if (sscanf_s(log[i].c_str(), "PROGRESS %d %d %d %d %n", &n.doneCount, &n.total, &n.failures, &n.seconds, &reads) >= 4) {
            if (reads > 0 && size_t(reads) < log[i].size()) n.name = log[i].substr(size_t(reads));
            a = n;
            return true;
        }
    }
    return false;
}

std::vector<Skin> loadSkins(const fs::path& file) {
    std::vector<Skin> r;
    std::ifstream f(file.c_str());
    for (std::string l; std::getline(f, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        const size_t a = l.find('\t'), b = a == std::string::npos ? a : l.find('\t', a + 1);
        if (b == std::string::npos) continue;
        r.push_back({l.substr(0, a), l.substr(a + 1, b - a - 1), l.substr(b + 1)});
    }
    return r;
}

std::pair<int, int> deleteSkins(const fs::path& cache) {
    std::vector<fs::path> files;
    std::error_code e;
    for (const auto& f : fs::directory_iterator(cache / L"skins", e))
        if (f.path().extension() == L".weapon") files.push_back(f.path());
    int failed = 0;
    for (const auto& f : files) {
        failed += !fs::remove(f, e);
        fs::remove(f.native() + L".version", e);
    }
    return {int(files.size()) - failed, failed};
}

fs::path skinFile(const fs::path& cache, const Skin& s) {
    return cache / L"skins" / (s.color.substr(s.color.rfind('/') + 1) + ".weapon");
}
