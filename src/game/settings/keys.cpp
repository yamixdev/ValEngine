#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "game/settings/keys.h"
#include "game/ui/language.h"
#include <windows.h>

const std::array<ActionInfo, kActionCount> kActionInfos{{{"forward", trLater("Forward"), 'W'}, {"back", trLater("Back"), 'S'},
    {"left", trLater("Left"), 'A'}, {"right", trLater("Right"), 'D'}, {"jump", trLater("Jump"), VK_SPACE}, {"crouch", trLater("Crouch"), VK_LCONTROL},
    {"walk", trLater("Walk"), VK_LSHIFT}, {"primary", trLater("Equip Primary Weapon"), '1'}, {"secondary", trLater("Equip Secondary Weapon"), '2'},
    {"melee", trLater("Equip Melee Weapon"), '3'}, {"last_weapon", trLater("Equip Last Used Weapon"), 0},
    {"next_weapon", trLater("Equip Next Weapon"), kWheelUp}, {"previous_weapon", trLater("Equip Previous Weapon"), kWheelDown}, {"fire", trLater("Primary Fire"), VK_LBUTTON},
    {"aim", trLater("Alternate Fire / Aim Down Sights"), VK_RBUTTON}, {"reload", trLater("Reload"), 'R'}, {"inspect", trLater("Inspect Weapon"), 'Y'},
    {"use", trLater("Use Object (Doors)"), 'F'}, {"spike", trLater("Use Spike (Defuse)"), '4'}, {"ability1", trLater("Use/Equip Ability: 1"), 'C'}, {"ability2", trLater("Use/Equip Ability: 2"), 'Q'},
    {"signature", trLater("Use/Equip Ability: Signature"), 'E'}, {"ultimate", trLater("Use/Equip Ability: Ultimate"), 'X'}, {"shop", trLater("Weapon Menu"), 'B'}, {"scoreboard", trLater("Show Scoreboard"), VK_TAB}, {"chat", trLater("Open Chat"), VK_RETURN},
    {"restart", trLater("Restart Drill"), VK_F5}}};
void Keys::standard() { for (size_t i = 0; i < t.size(); i++) t[i] = {kActionInfos[i].standard, 0}; }

void Keys::bind(int action, int place, int key) {
    if (key)
        for (auto& a : t)
            for (int& k : a)
                if (k == key) k = 0;
    t[size_t(action)][size_t(place)] = key;
}

std::string keyName(int k) {
    switch (k) {
        case 0:
            return "-";
        case kWheelUp:
            return trLater("Mouse Wheel Up");
        case kWheelDown:
            return trLater("Mouse Wheel Down");
        case VK_LBUTTON:
            return trLater("Left Mouse Button");
        case VK_RBUTTON:
            return trLater("Right Mouse Button");
        case VK_MBUTTON:
            return trLater("Middle Mouse Button");
        case VK_XBUTTON1:
            return trLater("Mouse Button 4");
        case VK_XBUTTON2:
            return trLater("Mouse Button 5");
        case VK_SPACE:
            return trLater("Space Bar");
        case VK_LSHIFT:
            return trLater("Left Shift");
        case VK_RSHIFT:
            return trLater("Right Shift");
        case VK_LCONTROL:
            return trLater("Left Ctrl");
        case VK_RCONTROL:
            return trLater("Right Ctrl");
        case VK_LMENU:
            return trLater("Left Alt");
        case VK_RMENU:
            return trLater("Right Alt");
        case VK_TAB:
            return trLater("Tab");
        case VK_CAPITAL:
            return trLater("Caps Lock");
        case VK_RETURN:
            return trLater("Enter");
        case VK_BACK:
            return trLater("Backspace");
        case VK_UP:
            return trLater("Up");
        case VK_DOWN:
            return trLater("Down");
        case VK_LEFT:
            return trLater("Left");
        case VK_RIGHT:
            return trLater("Right");
        case VK_INSERT:
            return trLater("Insert");
        case VK_DELETE:
            return trLater("Delete");
        case VK_HOME:
            return trLater("Home");
        case VK_END:
            return trLater("End");
        case VK_PRIOR:
            return trLater("Page Up");
        case VK_NEXT:
            return trLater("Page Down");
        case VK_PAUSE:
            return trLater("Pause");
        case VK_SCROLL:
            return trLater("Scroll Lock");
        case VK_NUMLOCK:
            return trLater("Num Lock");
        case VK_LWIN:
            return trLater("Left Win");
        case VK_RWIN:
            return trLater("Right Win");
        case VK_APPS:
            return trLater("Menu");
        case VK_MULTIPLY:
            return trLater("Num *");
        case VK_ADD:
            return trLater("Num +");
        case VK_SUBTRACT:
            return trLater("Num -");
        case VK_DECIMAL:
            return trLater("Num .");
        case VK_DIVIDE:
            return trLater("Num /");
    }
    if (k >= VK_NUMPAD0 && k <= VK_NUMPAD9) return "Num " + std::to_string(k - VK_NUMPAD0);
    if (k >= VK_F1 && k <= VK_F24) return "F" + std::to_string(k - VK_F1 + 1);
    if ((k >= '0' && k <= '9') || (k >= 'A' && k <= 'Z')) return std::string(1, char(k));
    // The others change place with the keyboard: what is printed on it applies.
    const UINT c = MapVirtualKeyW(UINT(k), MAPVK_VK_TO_CHAR) & 0x7FFF;
    if (c > 32) {
        const wchar_t w = wchar_t(c);
        char b[8]{};
        if (WideCharToMultiByte(CP_UTF8, 0, &w, 1, b, 7, nullptr, nullptr)) return b;
    }
    return "Key " + std::to_string(k);
}
