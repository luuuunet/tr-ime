#include "service.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <d2d1.h>
#include <dwrite.h>

namespace {
constexpr wchar_t kCandidateClass[] = L"TRIME.Candidates";
constexpr wchar_t kToolClass[] = L"TRIME.Toolbar";

CTextService *g_handler = nullptr;
HWND g_candidates = nullptr;
bool g_externalBar = false;
HWND g_toolbar = nullptr;
HWND g_lang = nullptr;
int g_langHover = -1;
HWND g_emoji = nullptr;
HWND g_symbols = nullptr;
const wchar_t *kSymPunct[] = {
    L"，", L"。", L"、", L"；", L"：", L"？", L"！", L"…", L"—", L"·",
    L"～", L"﹏", L"＿", L"‧", L"•", L"※", L"〃", L"々", L"〇", L"〆",
    L"＃", L"＆", L"＊", L"＋", L"－", L"＝", L"／", L"＼", L"｜", L"＿",
    L"‘", L"’", L"“", L"”", L"＇", L"＂", L"｀", L"＾", L"～", L"•",
    L"、", L"。", L"？", L"！", L"；", L"：", L"…", L"—", L"～", L"·",
};
const wchar_t *kSymBrace[] = {
    L"（", L"）", L"【", L"】", L"《", L"》", L"〈", L"〉", L"「", L"」",
    L"『", L"』", L"〔", L"〕", L"［", L"］", L"｛", L"｝", L"〖", L"〗",
    L"「", L"」", L"『", L"』", L"﹁", L"﹂", L"﹃", L"﹄", L"︵", L"︶",
    L"(", L")", L"[", L"]", L"{", L"}", L"<", L">", L"〈", L"〉",
    L"《", L"》", L"「", L"」", L"『", L"』", L"【", L"】", L"（", L"）",
};
const wchar_t *kSymMath[] = {
    L"＋", L"－", L"×", L"÷", L"＝", L"≠", L"≈", L"＜", L"＞", L"≤",
    L"≥", L"±", L"∓", L"∞", L"√", L"∛", L"π", L"°", L"′", L"″",
    L"∑", L"∏", L"∫", L"∮", L"∂", L"∇", L"∈", L"∉", L"⊂", L"⊃",
    L"⊆", L"⊇", L"∩", L"∪", L"∧", L"∨", L"¬", L"∀", L"∃", L"∅",
    L"∵", L"∴", L"∠", L"⊥", L"∥", L"∝", L"≡", L"≪", L"≫", L"∆",
};
const wchar_t *kSymOrder[] = {
    L"①", L"②", L"③", L"④", L"⑤", L"⑥", L"⑦", L"⑧", L"⑨", L"⑩",
    L"⑪", L"⑫", L"⑬", L"⑭", L"⑮", L"⑯", L"⑰", L"⑱", L"⑲", L"⑳",
    L"⑴", L"⑵", L"⑶", L"⑷", L"⑸", L"⑹", L"⑺", L"⑻", L"⑼", L"⑽",
    L"❶", L"❷", L"❸", L"❹", L"❺", L"❻", L"❼", L"❽", L"❾", L"❿",
    L"Ⅰ", L"Ⅱ", L"Ⅲ", L"Ⅳ", L"Ⅴ", L"Ⅵ", L"Ⅶ", L"Ⅷ", L"Ⅸ", L"Ⅹ",
    L"㈠", L"㈡", L"㈢", L"㈣", L"㈤", L"㈥", L"㈦", L"㈧", L"㈨", L"㈩",
};
const wchar_t *kSymUnit[] = {
    L"℃", L"℉", L"￥", L"$", L"€", L"£", L"¢", L"¥", L"%", L"‰",
    L"°", L"′", L"″", L"㎡", L"㎥", L"㎞", L"㎏", L"㎎", L"㎜", L"㎝",
    L"㎠", L"㎢", L"㏄", L"№", L"@", L"#", L"&", L"*", L"/", L"\\",
    L"|", L"^", L"~", L"µ", L"Ω", L"Å", L"‰", L"‱", L"℃", L"℉",
};
const wchar_t *kSymArrow[] = {
    L"←", L"→", L"↑", L"↓", L"↔", L"↕", L"↖", L"↗", L"↘", L"↙",
    L"⇐", L"⇒", L"⇑", L"⇓", L"⇔", L"⇕", L"⤴", L"⤵", L"↩", L"↪",
    L"➔", L"➜", L"➤", L"▶", L"◀", L"▲", L"▼", L"◁", L"▷", L"⇄",
    L"⇅", L"⇆", L"⬅", L"➡", L"⬆", L"⬇", L"↩", L"↪", L"⤴", L"⤵",
};
const wchar_t *kSymShape[] = {
    L"★", L"☆", L"●", L"○", L"■", L"□", L"◆", L"◇", L"▲", L"△",
    L"▼", L"▽", L"♥", L"♡", L"✓", L"✗", L"✦", L"✧", L"◎", L"◉",
    L"♠", L"♣", L"♦", L"❤", L"✳", L"✴", L"✶", L"✷", L"✸", L"✹",
    L"⬜", L"⬛", L"⬟", L"⬠", L"⬤", L"◻", L"◼", L"◽", L"◾", L"⬜",
};
const wchar_t *kSymMark[] = {
    L"©", L"®", L"™", L"§", L"¶", L"†", L"‡", L"♂", L"♀", L"♪",
    L"♫", L"☀", L"☁", L"☂", L"☃", L"✿", L"☎", L"☑", L"☒", L"☺",
    L"☻", L"☼", L"☽", L"☾", L"☎", L"☏", L"✉", L"✈", L"☘", L"☕",
    L"❀", L"❁", L"❃", L"❄", L"❅", L"❆", L"⚡", L"⭐", L"🌟", L"✨",
};
const wchar_t *kSymGreek[] = {
    L"Α", L"Β", L"Γ", L"Δ", L"Ε", L"Ζ", L"Η", L"Θ", L"Ι",
    L"Κ", L"Λ", L"Μ", L"Ν", L"Ξ", L"Ο", L"Π", L"Ρ", L"Σ",
    L"Τ", L"Υ", L"Φ", L"Χ", L"Ψ", L"Ω", L"α", L"β", L"γ", L"δ",
    L"ε", L"ζ", L"η", L"θ", L"ι", L"κ", L"λ", L"μ", L"ν", L"ξ",
    L"ο", L"π", L"ρ", L"σ", L"τ", L"υ", L"φ", L"χ", L"ψ", L"ω",
};
struct SymbolPage {
    const wchar_t *name;
    const wchar_t *const *items;
    int count;
};
const SymbolPage kSymbolPages[] = {
    {L"标点", kSymPunct, sizeof(kSymPunct) / sizeof(kSymPunct[0])},
    {L"括号", kSymBrace, sizeof(kSymBrace) / sizeof(kSymBrace[0])},
    {L"数学", kSymMath, sizeof(kSymMath) / sizeof(kSymMath[0])},
    {L"序号", kSymOrder, sizeof(kSymOrder) / sizeof(kSymOrder[0])},
    {L"单位", kSymUnit, sizeof(kSymUnit) / sizeof(kSymUnit[0])},
    {L"箭头", kSymArrow, sizeof(kSymArrow) / sizeof(kSymArrow[0])},
    {L"图形", kSymShape, sizeof(kSymShape) / sizeof(kSymShape[0])},
    {L"标记", kSymMark, sizeof(kSymMark) / sizeof(kSymMark[0])},
    {L"希腊", kSymGreek, sizeof(kSymGreek) / sizeof(kSymGreek[0])},
};
constexpr int kSymbolPageCount = sizeof(kSymbolPages) / sizeof(kSymbolPages[0]);
constexpr int kSymbolCols = 10;

int UiDpi(HWND hwnd) {
    if (!hwnd) hwnd = g_symbols ? g_symbols : GetForegroundWindow();
    UINT dpi = 96;
    using GetWinDpi = UINT (WINAPI *)(HWND);
    using GetCtx = HANDLE (WINAPI *)();
    using FromCtx = int (WINAPI *)(HANDLE);
    using GetMonDpi = HRESULT (WINAPI *)(HMONITOR, int, UINT *, UINT *);
    static auto getWinDpi = reinterpret_cast<GetWinDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    static auto getCtx = reinterpret_cast<GetCtx>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetThreadDpiAwarenessContext"));
    static auto fromCtx = reinterpret_cast<FromCtx>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAwarenessFromDpiAwarenessContext"));
    static HMODULE shcore = LoadLibraryW(L"shcore.dll");
    static auto getMonDpi = shcore ? reinterpret_cast<GetMonDpi>(GetProcAddress(shcore, "GetDpiForMonitor")) : nullptr;
    const bool aware = getCtx && fromCtx && fromCtx(getCtx()) > 0;
    if (aware && getWinDpi && hwnd) dpi = getWinDpi(hwnd);
    HMONITOR monitor = MonitorFromWindow(hwnd ? hwnd : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    UINT mx = 96;
    UINT my = 96;
    if (getMonDpi && monitor && SUCCEEDED(getMonDpi(monitor, 0, &mx, &my)) && mx >= 96) {
        if (aware) dpi = mx;
        else if (mx >= 144) dpi = 120;
    }
    if (dpi < 96) dpi = 96;
    MONITORINFO box{};
    box.cbSize = sizeof(box);
    if (monitor && GetMonitorInfoW(monitor, &box)) {
        const int pixels = box.rcMonitor.bottom - box.rcMonitor.top;
        if (aware || mx <= 108) {
            if (pixels >= 2800 && dpi < 168) dpi = 168;
            else if (pixels >= 2000 && dpi < 144) dpi = 144;
            else if (pixels >= 1600 && dpi < 120) dpi = 120;
        }
    }
    if (dpi > 360) dpi = 360;
    return static_cast<int>(dpi);
}

int U(int logical) {
    int value = MulDiv(logical, UiDpi(nullptr), 96);
    return value < 1 ? 1 : value;
}

int SymbolDpi() {
    return UiDpi(g_symbols);
}

int g_symbolFit = 100;
int Sym(int logical) {
    return MulDiv(MulDiv(logical, SymbolDpi(), 96), g_symbolFit, 100);
}

int SymbolCell() { return Sym(46); }
int SymbolTabH() { return Sym(36); }
bool g_symbolDrag = false;
bool g_symbolDragMoved = false;
POINT g_symbolDragPt{};
POINT g_symbolDragWin{};
bool g_symbolPosKnown = false;
int g_symbolX = 0;
int g_symbolY = 0;
int g_symbolTab = 0;
int g_symbolHover = -1;
int g_symbolPick = 0;

RECT SymbolCloseBox(HWND hwnd) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int size = Sym(24);
    const int y = (SymbolTabH() - size) / 2;
    return {client.right - size - Sym(8), y < 0 ? 0 : y, client.right - Sym(8), (y < 0 ? 0 : y) + size};
}
HWND g_settings = nullptr;
bool g_cnPunct = true;
bool g_fullWidth = false;
bool g_optPredict = false;
bool g_optLearn = true;
bool g_optFix = true;
bool g_optMix = true;
bool g_optCustom = true;
bool g_optFuzzy = true;
bool g_wubi = false;
bool g_wubiAuto = true;
bool g_keyShift = true;
bool g_keyCtrl = false;
bool g_keyWidth = false;
bool g_keyPunct = true;
bool g_keyScript = false;
bool g_keyMinus = true;
bool g_keyBracket = true;
bool g_keyComma = false;
bool g_keySemi = false;
bool g_keySideCtrl = false;
bool g_keyV = true;
bool g_keyTab = false;
bool g_vertical = false;
bool g_hotLoaded = false;
int g_setScroll = 0;
int g_setPage = 0;
int g_setHoverKind = 0;
int g_setHoverIndex = -1;
bool g_setTrack = false;
struct SetItem {
    const wchar_t *name;
    const wchar_t *hint;
    const char *id;
    bool *flag;
};
SetItem kItems[] = {
    {L"词语联想", L"", "predict", &g_optPredict},
    {L"自学习", L"", "learn", &g_optLearn},
    {L"自动纠错", L"", "fix", &g_optFix},
    {L"剪贴板", L"", "clip", nullptr},
    {L"使用 Shift 切换中英文", L"Shift", "hot", &g_keyShift},
    {L"使用 Ctrl 切换中英文", L"Ctrl", "hot", &g_keyCtrl},
    {L"中英文标点切换", L"Ctrl + .", "hot", &g_keyPunct},
    {L"全半角切换", L"Shift + 空格", "hot", &g_keyWidth},
    {L"简繁体切换", L"Ctrl + Shift + F", "hot", &g_keyScript},
    {L"减号等号翻页", L"-  =", "hot", &g_keyMinus},
    {L"左右中括号翻页", L"[  ]", "hot", &g_keyBracket},
    {L"逗号句号翻页", L"， 。", "hot", &g_keyComma},
    {L"Tab 翻页", L"Tab，Shift+Tab 往回", "hot", &g_keyTab},
    {L"分号引号选第 2、3 个", L";  '", "hot", &g_keySemi},
    {L"左右 Ctrl 选第 2、3 个", L"Ctrl", "hot", &g_keySideCtrl},
    {L"V 模式", L"V", "hot", &g_keyV},
    {L"垂直排列", L"", "bar", &g_vertical},
    {L"隐藏工具栏", L"", "hide", nullptr},
};
constexpr int kSetAll = sizeof(kItems) / sizeof(kItems[0]);
int kSetW = 1080;
int kSetH = 740;
int kNavW = 268;
constexpr COLORREF kAccent = RGB(7, 193, 96);
constexpr COLORREF kAccentSoft = RGB(225, 247, 234);
constexpr COLORREF kPaper = RGB(232, 245, 237);
constexpr COLORREF kInk = RGB(23, 48, 36);
constexpr COLORREF kMuted = RGB(90, 122, 104);
constexpr COLORREF kCard = RGB(255, 255, 255);

int S(int px) {
    int value = px * kSetH / 740;
    if (value < px * 9 / 10) value = px * 9 / 10;
    if (value > px * 3 / 2) value = px * 3 / 2;
    return value < 1 ? 1 : value;
}

void FitSettings() {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left;
    const int workH = work.bottom - work.top;
    const int dpi = UiDpi(g_settings);
    auto dip = [&](int px) {
        int value = MulDiv(px, dpi, 96);
        return value < 1 ? 1 : value;
    };
    kSetW = workW * 68 / 100;
    kSetH = workH * 76 / 100;
    if (kSetW > dip(1180)) kSetW = dip(1180);
    if (kSetH > dip(820)) kSetH = dip(820);
    if (kSetW > workW - dip(48)) kSetW = workW - dip(48);
    if (kSetH > workH - dip(40)) kSetH = workH - dip(40);
    if (kSetW < dip(880) && workW > dip(980)) kSetW = workW - dip(48);
    if (kSetH < dip(640) && workH > dip(700)) kSetH = workH - dip(40);
    if (kSetW < dip(720)) kSetW = workW > dip(760) ? workW - dip(24) : workW;
    if (kSetH < dip(520)) kSetH = workH > dip(560) ? workH - dip(24) : workH;
    if (kSetW > workW - dip(16)) kSetW = workW - dip(16);
    if (kSetH > workH - dip(16)) kSetH = workH - dip(16);
    if (kSetW < dip(640)) kSetW = workW;
    if (kSetH < dip(420)) kSetH = workH;
    kNavW = kSetW * 24 / 100;
    if (kNavW < S(200)) kNavW = S(200);
    if (kNavW > S(280)) kNavW = S(280);
    if (kNavW > kSetW / 3) kNavW = kSetW / 3;
}
void ShowClipboardPanel();
std::wstring BarFile(const wchar_t *name);
int g_fontSize = 14;
bool g_fontAuto = true;
bool g_sliding = false;
POINT g_anchor{};
RECT g_lastText{};
constexpr int kSlots = 8;
int UiGrip() { return U(18); }
int UiIcon() { return U(32); }
int UiChip() { return U(34); }
int UiToolH() { return U(34); }
int UiToolSpan() { return UiGrip() + kSlots * UiIcon(); }
HWND g_tip = nullptr;
HWND g_notice = nullptr;
UINT_PTR g_noticeTimer = 0;
HWND g_clipWnd = nullptr;
std::vector<std::wstring> g_clipItems;
bool g_clipLoaded = false;
int g_clipHover = -1;

std::wstring DecodeClip(const std::string &text) {
    std::string raw;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            char next = text[++i];
            raw.push_back(next == 'n' ? '\n' : next);
        } else raw.push_back(text[i]);
    }
    if (raw.empty()) return L"";
    int count = MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    std::wstring out(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), &out[0], count);
    return out;
}

void LoadClipItems() {
    g_clipLoaded = true;
    g_clipItems.clear();
    const std::wstring path = BarFile(L"clipboard.txt");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    std::string data;
    char buffer[4096];
    size_t count = 0;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) data.append(buffer, count);
    fclose(file);
    size_t at = 0;
    while (at < data.size() && g_clipItems.size() < 30) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        g_clipItems.push_back(DecodeClip(line));
    }
}

std::vector<std::wstring> g_userPhrases;
std::vector<std::wstring> g_userCodes;
int g_phraseScroll = 0;
bool g_clipWatch = false;
HWND g_phraseBox = nullptr;

std::string WideUtf8(const std::wstring &text) {
    if (text.empty()) return "";
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count, nullptr, nullptr);
    return out;
}

std::wstring Utf8Wide(const std::string &text) {
    if (text.empty()) return L"";
    const int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count);
    return out;
}

std::string EncodeClipLine(const std::wstring &text) {
    const std::string utf8 = WideUtf8(text);
    std::string out;
    for (unsigned char ch : utf8) {
        if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') continue;
        else out.push_back(static_cast<char>(ch));
    }
    return out;
}

void SaveClipItems() {
    const std::wstring path = BarFile(L"clipboard.txt");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    for (const std::wstring &item : g_clipItems) {
        const std::string line = EncodeClipLine(item);
        fwrite(line.data(), 1, line.size(), file);
        fputc('\n', file);
    }
    fclose(file);
}

std::wstring ReadClipboardText() {
    if (!OpenClipboard(nullptr)) return L"";
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    std::wstring out;
    if (data) {
        const wchar_t *text = static_cast<const wchar_t *>(GlobalLock(data));
        if (text) out.assign(text);
        GlobalUnlock(data);
    }
    CloseClipboard();
    return out;
}

void NoteClipboardText(const std::wstring &incoming) {
    if (!g_clipLoaded) LoadClipItems();
    std::wstring text;
    for (wchar_t ch : incoming) {
        if (ch == L'\r') continue;
        text.push_back(ch);
    }
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\n' || text.front() == L'\t')) text.erase(text.begin());
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\n' || text.back() == L'\t')) text.pop_back();
    if (text.empty() || text.size() > 800) return;
    g_clipItems.erase(std::remove(g_clipItems.begin(), g_clipItems.end(), text), g_clipItems.end());
    g_clipItems.insert(g_clipItems.begin(), text);
    if (g_clipItems.size() > 30) g_clipItems.resize(30);
    SaveClipItems();
    if (g_settings && IsWindowVisible(g_settings)) InvalidateRect(g_settings, nullptr, FALSE);
    if (g_clipWnd && IsWindowVisible(g_clipWnd)) InvalidateRect(g_clipWnd, nullptr, FALSE);
}

void CaptureClipboard() {
    NoteClipboardText(ReadClipboardText());
}

void LoadUserPhrases() {
    g_userPhrases.clear();
    g_userCodes.clear();
    const std::wstring path = BarFile(L"phrases.txt");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    std::string data;
    char buffer[4096];
    size_t count = 0;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) data.append(buffer, count);
    fclose(file);
    size_t at = 0;
    while (at < data.size() && g_userPhrases.size() < 80) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::string code;
        std::string phrase = line;
        const size_t tab = line.find('\t');
        if (tab != std::string::npos) {
            code = line.substr(0, tab);
            phrase = line.substr(tab + 1);
        }
        const std::wstring text = Utf8Wide(phrase);
        if (text.empty()) continue;
        g_userPhrases.push_back(text);
        g_userCodes.push_back(Utf8Wide(code));
    }
}

void SaveUserPhrases() {
    const std::wstring path = BarFile(L"phrases.txt");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    for (size_t i = 0; i < g_userPhrases.size(); ++i) {
        if (i < g_userCodes.size() && !g_userCodes[i].empty()) {
            const std::string code = WideUtf8(g_userCodes[i]);
            fwrite(code.data(), 1, code.size(), file);
            fputc('\t', file);
        }
        const std::string phrase = WideUtf8(g_userPhrases[i]);
        fwrite(phrase.data(), 1, phrase.size(), file);
        fputc('\n', file);
    }
    fclose(file);
}

void AppendCustomLine(const std::wstring &code, const std::wstring &text) {
    const std::wstring path = BarFile(L"custom.txt");
    if (path.empty() || code.empty() || text.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"ab") != 0 || !file) return;
    const std::string line = WideUtf8(code) + "\t" + WideUtf8(text) + "\n";
    fwrite(line.data(), 1, line.size(), file);
    fclose(file);
    if (g_handler) g_handler->InjectKey("custom:reload");
}

void RemoveCustomLine(const std::wstring &code, const std::wstring &text) {
    const std::wstring path = BarFile(L"custom.txt");
    if (path.empty() || code.empty()) return;
    FILE *file = nullptr;
    std::string data;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    char buffer[4096];
    size_t count = 0;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) data.append(buffer, count);
    fclose(file);
    std::string kept;
    size_t at = 0;
    while (at < data.size()) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab = line.find('\t');
        const bool drop = tab != std::string::npos && Utf8Wide(line.substr(0, tab)) == code && Utf8Wide(line.substr(tab + 1)) == text;
        if (!drop) {
            kept += line;
            kept.push_back('\n');
        }
    }
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    fwrite(kept.data(), 1, kept.size(), file);
    fclose(file);
    if (g_handler) g_handler->InjectKey("custom:reload");
}

void OpenPhraseBox();
wchar_t g_tipText[160]{};
int g_hoverSlot = -1;
bool g_trackLeave = false;
bool g_barHidden = false;
bool g_hideLoaded = false;
bool g_showMode = true;
bool g_showWidth = true;
bool g_showPunct = true;
bool g_showScript = true;
bool g_showEmoji = true;
bool g_barConfigLoaded = false;
bool g_toolKnown = false;
int g_toolX = 0;
int g_toolY = 0;
bool g_dragging = false;
bool g_dragMoved = false;
POINT g_dragCursor{};
POINT g_dragOrigin{};
constexpr int kEmojiCols = 8;
constexpr int kEmojiRows = 6;
int EmojiCell() { return U(72); }
int EmojiTabH() { return U(52); }
int EmojiW() { return kEmojiCols * EmojiCell(); }
int EmojiH() { return kEmojiRows * EmojiCell() + EmojiTabH(); }
int g_emojiTab = 0;
const wchar_t *kSmile[] = {
    L"😀", L"😃", L"😄", L"😁", L"😆", L"😅", L"🤣", L"😂",
    L"🙂", L"😉", L"😊", L"😇", L"🥰", L"😍", L"😘", L"😗",
    L"😙", L"😚", L"😋", L"😛", L"😜", L"🤪", L"😝", L"🤑",
    L"🤗", L"🤭", L"🤫", L"🤔", L"🤐", L"🤨", L"😐", L"😑",
    L"😏", L"😒", L"🙄", L"😬", L"😌", L"😔", L"😪", L"🤤",
    L"😴", L"😷", L"🤒", L"🤕", L"🤢", L"🤮", L"🥵", L"🥶",
};
const wchar_t *kPeople[] = {
    L"👋", L"🤚", L"🖐️", L"✋", L"🖖", L"👌", L"🤌", L"🤏",
    L"✌️", L"🤞", L"🤟", L"🤘", L"🤙", L"👈", L"👉", L"👆",
    L"👇", L"☝️", L"👍", L"👎", L"✊", L"👊", L"🤛", L"🤜",
    L"👏", L"🙌", L"👐", L"🤲", L"🤝", L"🙏", L"💪", L"🦾",
    L"👶", L"🧒", L"👦", L"👧", L"🧑", L"👨", L"👩", L"🧓",
    L"👴", L"👵", L"👮", L"👷", L"💂", L"🤴", L"👸", L"🦸",
};
const wchar_t *kNature[] = {
    L"🐶", L"🐱", L"🐭", L"🐹", L"🐰", L"🦊", L"🐻", L"🐼",
    L"🐨", L"🐯", L"🦁", L"🐮", L"🐷", L"🐸", L"🐵", L"🐔",
    L"🐧", L"🐦", L"🐤", L"🦆", L"🦅", L"🦉", L"🦇", L"🐺",
    L"🐴", L"🦄", L"🐝", L"🐛", L"🦋", L"🐌", L"🐞", L"🐢",
    L"🐍", L"🦎", L"🐙", L"🦑", L"🦐", L"🦀", L"🐠", L"🐟",
    L"🐬", L"🐳", L"🦈", L"🌸", L"🌹", L"🌻", L"🌈", L"⭐",
};
const wchar_t *kFood[] = {
    L"🍎", L"🍐", L"🍊", L"🍋", L"🍌", L"🍉", L"🍇", L"🍓",
    L"🍒", L"🍑", L"🥭", L"🍍", L"🥝", L"🍅", L"🥑", L"🥦",
    L"🌽", L"🥕", L"🍞", L"🥐", L"🧀", L"🥚", L"🍳", L"🥞",
    L"🥓", L"🍔", L"🍟", L"🍕", L"🌭", L"🥪", L"🌮", L"🍜",
    L"🍣", L"🍱", L"🍲", L"🍦", L"🍩", L"🍪", L"🎂", L"🍰",
    L"☕", L"🍵", L"🧋", L"🥤", L"🍺", L"🍻", L"🍷", L"🥂",
};
const wchar_t *kActivity[] = {
    L"⚽", L"🏀", L"🏈", L"⚾", L"🎾", L"🏐", L"🏉", L"🎱",
    L"🏓", L"🏸", L"🥅", L"⛳", L"🏹", L"🎣", L"🥊", L"🥋",
    L"⛸️", L"🎿", L"🏂", L"🏋️", L"🤸", L"⛹️", L"🤺", L"🏇",
    L"🏄", L"🏊", L"🚴", L"🚵", L"🏆", L"🥇", L"🥈", L"🥉",
    L"🎯", L"🎮", L"🎲", L"🎳", L"🎸", L"🎹", L"🥁", L"🎤",
    L"🎧", L"🎨", L"🎬", L"🎪", L"🎭", L"🎁", L"🎉", L"🎊",
};
const wchar_t *kTravel[] = {
    L"🚗", L"🚕", L"🚙", L"🚌", L"🚎", L"🏎️", L"🚓", L"🚑",
    L"🚒", L"🚐", L"🚚", L"🚛", L"🚜", L"🏍️", L"🛵", L"🚲",
    L"✈️", L"🛫", L"🛬", L"🚀", L"🛸", L"🚁", L"⛵", L"🚢",
    L"🏠", L"🏡", L"🏢", L"🏥", L"🏦", L"🏨", L"🏫", L"🏪",
    L"🗼", L"🗽", L"⛰️", L"🌋", L"🏕️", L"🏖️", L"🏝️", L"🌅",
    L"🌃", L"🌆", L"🌇", L"🌉", L"🌌", L"🎆", L"🎇", L"🗾",
};
const wchar_t *kObjects[] = {
    L"⌚", L"📱", L"💻", L"⌨️", L"🖥️", L"🖨️", L"🖱️", L"📷",
    L"📸", L"📹", L"📺", L"📻", L"📞", L"☎️", L"💡", L"🔦",
    L"📕", L"📗", L"📘", L"📙", L"📚", L"📖", L"📝", L"✏️",
    L"📌", L"📎", L"✂️", L"🔒", L"🔓", L"🔑", L"🔨", L"🧰",
    L"💊", L"💉", L"💰", L"💳", L"💎", L"📦", L"📫", L"📧",
    L"📅", L"📈", L"📉", L"🗑️", L"🛒", L"🧸", L"🎁", L"🎈",
};
const wchar_t *kMarks[] = {
    L"❤️", L"🧡", L"💛", L"💚", L"💙", L"💜", L"🖤", L"💔",
    L"❣️", L"💕", L"💞", L"💓", L"💗", L"💖", L"💘", L"💝",
    L"✅", L"❌", L"⭕", L"❗", L"❓", L"💯", L"🔥", L"✨",
    L"🌟", L"💫", L"💥", L"💢", L"💤", L"⚠️", L"🚫", L"♻️",
    L"✳️", L"❇️", L"🔱", L"🔰", L"🔴", L"🟠", L"🟡", L"🟢",
    L"🔵", L"🟣", L"⚫", L"⚪", L"🔶", L"🔷", L"▪️", L"▫️",
};
const wchar_t *kFlags[] = {
    L"🇨🇳", L"🇺🇸", L"🇯🇵", L"🇰🇷", L"🇬🇧", L"🇫🇷", L"🇩🇪", L"🇮🇹",
    L"🇪🇸", L"🇷🇺", L"🇧🇷", L"🇦🇺", L"🇨🇦", L"🇮🇳", L"🇸🇬", L"🇲🇾",
    L"🇹🇭", L"🇻🇳", L"🇵🇭", L"🇮🇩", L"🇹🇷", L"🇸🇦", L"🇦🇪", L"🇲🇽",
    L"🇭🇰", L"🇲🇴", L"🇹🇼", L"🏁", L"🚩", L"🎌", L"🏴", L"🏳️",
};
const wchar_t *const *kEmojiPages[] = {kSmile, kPeople, kNature, kFood, kActivity, kTravel, kObjects, kMarks, kFlags};
const int kEmojiCounts[] = {
    sizeof(kSmile) / sizeof(kSmile[0]), sizeof(kPeople) / sizeof(kPeople[0]), sizeof(kNature) / sizeof(kNature[0]),
    sizeof(kFood) / sizeof(kFood[0]), sizeof(kActivity) / sizeof(kActivity[0]), sizeof(kTravel) / sizeof(kTravel[0]),
    sizeof(kObjects) / sizeof(kObjects[0]), sizeof(kMarks) / sizeof(kMarks[0]), sizeof(kFlags) / sizeof(kFlags[0]),
};
const wchar_t *kEmojiTabs[] = {L"😀", L"👋", L"🐻", L"🍔", L"⚽", L"🚗", L"💡", L"❤️", L"🇨🇳", L"符"};
constexpr int kEmojiTabCount = sizeof(kEmojiTabs) / sizeof(kEmojiTabs[0]);

void DrawColorText(HDC dc, const RECT &box, const wchar_t *text, float size) {
    if (!text || !text[0]) return;
    static ID2D1Factory *factory = nullptr;
    static IDWriteFactory *writer = nullptr;
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &factory))) return;
    if (!writer && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&writer)))) return;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        0, 0, D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE);
    ID2D1DCRenderTarget *target = nullptr;
    if (FAILED(factory->CreateDCRenderTarget(&props, &target)) || !target) return;
    RECT rc = box;
    if (FAILED(target->BindDC(dc, &rc))) {
        target->Release();
        return;
    }
    IDWriteTextFormat *format = nullptr;
    writer->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &format);
    if (!format) {
        target->Release();
        return;
    }
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ID2D1SolidColorBrush *brush = nullptr;
    if (SUCCEEDED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush)) && brush) {
        target->BeginDraw();
        const D2D1_RECT_F layout = D2D1::RectF(0, 0, static_cast<float>(rc.right - rc.left), static_cast<float>(rc.bottom - rc.top));
        target->DrawText(text, static_cast<UINT32>(wcslen(text)), format, layout, brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        target->EndDraw();
        brush->Release();
    }
    format->Release();
    target->Release();
}
std::vector<std::wstring> g_items;
std::vector<std::wstring> g_cats;
std::vector<RECT> g_itemRects;
RECT g_prevRect{};
RECT g_nextRect{};
RECT g_punctRect{};
RECT g_emojiRect{};
int g_hover = 0;
int g_toolHover = 0;
bool g_ready = false;
bool g_candTrack = false;
HWND g_candidateOwner = nullptr;

HWND ForegroundRoot() {
    HWND fg = GetForegroundWindow();
    if (!fg) return nullptr;
    HWND root = GetAncestor(fg, GA_ROOT);
    return root ? root : fg;
}

bool ForegroundHere() {
    HWND foreground = GetForegroundWindow();
    if (!foreground) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    return pid == GetCurrentProcessId();
}

// 快捷键、工具栏的设置写在 %APPDATA%\TRIME 里，每个程序各自缓存一份。
// 在别的程序里改了设置，这里按文件修改时间重新读，不用关掉重开。
ULONGLONG ConfigStamp(const wchar_t *name) {
    const std::wstring path = BarFile(name);
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (path.empty() || !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<ULONGLONG>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
}

void SyncConfigFiles() {
    static bool first = true;
    static ULONGLONG checked = 0;
    static ULONGLONG hot = 0;
    static ULONGLONG bar = 0;
    static ULONGLONG hide = 0;
    const ULONGLONG now = GetTickCount64();
    if (!first && now - checked < 300) return;
    checked = now;
    const ULONGLONG nextHot = ConfigStamp(L"hotkey.cfg");
    const ULONGLONG nextBar = ConfigStamp(L"toolbar.cfg");
    const ULONGLONG nextHide = ConfigStamp(L"toolbar.hide");
    if (!first) {
        if (nextHot != hot) g_hotLoaded = false;
        if (nextBar != bar) g_barConfigLoaded = false;
        if (nextHide != hide) g_hideLoaded = false;
    }
    first = false;
    hot = nextHot;
    bar = nextBar;
    hide = nextHide;
}

void LoadHotkeys() {
    SyncConfigFiles();
    if (g_hotLoaded) return;
    g_hotLoaded = true;
    const std::wstring path = BarFile(L"hotkey.cfg");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"r") != 0 || !file) return;
    char line[80];
    while (fgets(line, sizeof(line), file)) {
        char key[32]{};
        int value = 0;
        if (sscanf_s(line, "%31[^=]=%d", key, static_cast<unsigned>(sizeof(key)), &value) != 2) continue;
        const bool on = value != 0;
        bool *flag = nullptr;
        if (strcmp(key, "shift") == 0) flag = &g_keyShift;
        else if (strcmp(key, "ctrl") == 0) flag = &g_keyCtrl;
        else if (strcmp(key, "width") == 0) flag = &g_keyWidth;
        else if (strcmp(key, "punct") == 0) flag = &g_keyPunct;
        else if (strcmp(key, "script") == 0) flag = &g_keyScript;
        else if (strcmp(key, "minus") == 0) flag = &g_keyMinus;
        else if (strcmp(key, "bracket") == 0) flag = &g_keyBracket;
        else if (strcmp(key, "comma") == 0) flag = &g_keyComma;
        else if (strcmp(key, "semi") == 0) flag = &g_keySemi;
        else if (strcmp(key, "sidectrl") == 0) flag = &g_keySideCtrl;
        else if (strcmp(key, "vmode") == 0) flag = &g_keyV;
        else if (strcmp(key, "tab") == 0) flag = &g_keyTab;
        if (flag) *flag = on;
    }
    fclose(file);
}

void SaveHotkeys() {
    const std::wstring path = BarFile(L"hotkey.cfg");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w") != 0 || !file) return;
    fprintf(file, "shift=%d\nctrl=%d\nwidth=%d\npunct=%d\nscript=%d\nminus=%d\nbracket=%d\ncomma=%d\nsemi=%d\nsidectrl=%d\nvmode=%d\ntab=%d\n",
        g_keyShift ? 1 : 0, g_keyCtrl ? 1 : 0, g_keyWidth ? 1 : 0, g_keyPunct ? 1 : 0, g_keyScript ? 1 : 0,
        g_keyMinus ? 1 : 0, g_keyBracket ? 1 : 0, g_keyComma ? 1 : 0, g_keySemi ? 1 : 0, g_keySideCtrl ? 1 : 0, g_keyV ? 1 : 0, g_keyTab ? 1 : 0);
    fclose(file);
}

std::wstring BarFile(const wchar_t *name) {
    wchar_t appdata[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) return L"";
    std::wstring dir = std::wstring(appdata) + L"\\TRIME";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\" + name;
}

void LoadBarHidden() {
    SyncConfigFiles();
    if (g_hideLoaded) return;
    g_hideLoaded = true;
    const std::wstring path = BarFile(L"toolbar.hide");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"r") != 0 || !file) return;
    int flag = 0;
    if (fwscanf_s(file, L"%d", &flag) == 1) g_barHidden = flag != 0;
    fclose(file);
}

void SaveBarHidden() {
    const std::wstring path = BarFile(L"toolbar.hide");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w") != 0 || !file) return;
    fwprintf(file, L"%d\n", g_barHidden ? 1 : 0);
    fclose(file);
}

void HideTip();

void LoadBarConfig() {
    SyncConfigFiles();
    if (g_barConfigLoaded) return;
    g_barConfigLoaded = true;
    const std::wstring path = BarFile(L"toolbar.cfg");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"r") != 0 || !file) return;
    char key[32]{};
    int value = 0;
    while (fscanf_s(file, "%31[^=]=%d\n", key, static_cast<unsigned>(sizeof(key)), &value) == 2) {
        const bool on = value != 0;
        if (strcmp(key, "mode") == 0) g_showMode = on;
        else if (strcmp(key, "width") == 0) g_showWidth = on;
        else if (strcmp(key, "punct") == 0) g_showPunct = on;
        else if (strcmp(key, "script") == 0) g_showScript = on;
        else if (strcmp(key, "emoji") == 0) g_showEmoji = on;
        else if (strcmp(key, "vertical") == 0) g_vertical = on;
    }
    fclose(file);
}

void SaveBarConfig() {
    const std::wstring path = BarFile(L"toolbar.cfg");
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w") != 0 || !file) return;
    fprintf(file, "mode=%d\nwidth=%d\npunct=%d\nscript=%d\nemoji=%d\nvertical=%d\n",
        g_showMode ? 1 : 0, g_showWidth ? 1 : 0, g_showPunct ? 1 : 0, g_showScript ? 1 : 0, g_showEmoji ? 1 : 0, g_vertical ? 1 : 0);
    fclose(file);
}

void ResetBarConfig() {
    g_showMode = g_showWidth = g_showPunct = g_showScript = g_showEmoji = true;
    g_vertical = false;
    SaveBarConfig();
}

int ShownSlots(int *out, int cap) {
    LoadBarConfig();
    int count = 0;
    auto add = [&](bool on, int id) {
        if (on && count < cap) out[count++] = id;
    };
    add(g_showMode, 1);
    add(g_showWidth, 3);
    add(g_showPunct, 2);
    add(g_showScript, 4);
    add(g_showEmoji, 6);
    add(true, 7);
    return count;
}

int ToolAlong() {
    int slots[8]{};
    const int count = ShownSlots(slots, 8);
    return UiGrip() + (count > 0 ? count : 1) * UiIcon();
}

void HidePanels() {
    if (g_emoji) ShowWindow(g_emoji, SW_HIDE);
    if (g_symbols) ShowWindow(g_symbols, SW_HIDE);
    if (g_settings) ShowWindow(g_settings, SW_HIDE);
    if (g_lang) ShowWindow(g_lang, SW_HIDE);
}

void RefreshBar() {
    LoadBarHidden();
    LoadBarConfig();
    if (!g_toolbar) return;
    if (!ForegroundHere()) {
        if (g_candidates && IsWindowVisible(g_candidates)) ShowWindow(g_candidates, SW_HIDE);
        if (IsWindowVisible(g_toolbar)) {
            ShowWindow(g_toolbar, SW_HIDE);
            HidePanels();
            HideTip();
        }
        return;
    }
    const int span = ToolAlong();
    const int width = g_barHidden ? UiChip() : (g_vertical ? UiToolH() : span);
    const int height = g_barHidden ? UiChip() : (g_vertical ? span : UiToolH());
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (g_toolX < work.left) g_toolX = work.left;
    if (g_toolY < work.top) g_toolY = work.top;
    if (g_toolX > work.right - width) g_toolX = work.right - width;
    if (g_toolY > work.bottom - height) g_toolY = work.bottom - height;
    RECT now{};
    GetWindowRect(g_toolbar, &now);
    const bool same = IsWindowVisible(g_toolbar) && now.left == g_toolX && now.top == g_toolY && now.right - now.left == width && now.bottom - now.top == height;
    if (!same) {
        SetWindowPos(g_toolbar, HWND_TOPMOST, g_toolX, g_toolY, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        const int radius = height / 2 > 8 ? height / 2 : 8;
        SetWindowRgn(g_toolbar, CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius), TRUE);
        InvalidateRect(g_toolbar, nullptr, TRUE);
    }
    if (g_barHidden) HidePanels();
    UiFollowFocus(true);
}

int HitSlot(int x, int y) {
    if (g_barHidden) return 9;
    int slots[8]{};
    const int count = ShownSlots(slots, 8);
    const int along = g_vertical ? y : x;
    if (along < UiGrip()) return 0;
    const int index = (along - UiGrip()) / UiIcon();
    if (index < 0 || index >= count) return -1;
    return slots[index];
}

const wchar_t *TipText(int slot) {
    switch (slot) {
    case 0: return L"拖动";
    case 1: return g_wubi ? L"五笔，点击切换" : L"选择语言";
    case 2: return g_cnPunct ? L"中文标点" : L"英文标点";
    case 3: return g_fullWidth ? L"全角" : L"半角";
    case 4: return g_handler && g_handler->TraditionalMode() ? L"繁体中文" : L"简体中文";
    case 6: return L"表情符号/符号";
    case 7: return L"打开设置";
    case 9: return L"展开";
    default: return L"";
    }
}

void HideTip() {
    if (g_tip) ShowWindow(g_tip, SW_HIDE);
}

void ShowTip(HWND bar, int slot) {
    const wchar_t *text = TipText(slot);
    if (!text[0] || !g_tip) {
        HideTip();
        return;
    }
    wcsncpy_s(g_tipText, text, _TRUNCATE);
    HDC dc = GetDC(g_tip);
    HFONT font = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, g_tipText, static_cast<int>(wcslen(g_tipText)), &size);
    SelectObject(dc, old);
    DeleteObject(font);
    ReleaseDC(g_tip, dc);
    const int width = size.cx + 28;
    const int height = 36;
    RECT barRc{};
    GetWindowRect(bar, &barRc);
    int origin = 0;
    int extent = UiGrip();
    int slots[8]{};
    const int count = ShownSlots(slots, 8);
    for (int i = 0; i < count; ++i) {
        if (slots[i] != slot) continue;
        origin = UiGrip() + i * UiIcon();
        extent = origin + UiIcon();
    }
    if (slot == 9) {
        origin = 0;
        extent = UiChip();
    }
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = g_vertical ? barRc.right + 8 : barRc.left + (origin + extent) / 2 - width / 2;
    int y = g_vertical ? barRc.top + (origin + extent) / 2 - height / 2 : barRc.top - height - 8;
    if (y < work.top + 4) y = barRc.bottom + 8;
    if (x < work.left + 4) x = work.left + 4;
    if (x + width > work.right - 4) x = work.right - width - 4;
    SetWindowPos(g_tip, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_tip, nullptr, TRUE);
}

void ShowBarMenu(HWND) {
    if (g_handler) g_handler->ShowSettingsMenu();
}

void RememberHover(HWND hwnd, int x, int y) {
    const int slot = HitSlot(x, y);
    if (slot == g_hoverSlot) return;
    g_hoverSlot = slot;
    InvalidateRect(hwnd, nullptr, FALSE);
    if (slot < 0) HideTip();
    else ShowTip(hwnd, slot);
}

void DrawBarFace(HDC dc, const RECT &client) {
    static ID2D1Factory *factory = nullptr;
    static IDWriteFactory *writer = nullptr;
    static ID2D1StrokeStyle *round = nullptr;
    if (!factory && FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, &factory))) return;
    if (!writer && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&writer)))) return;
    if (!round) {
        factory->CreateStrokeStyle(
            D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
            nullptr, 0, &round);
    }
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        0, 0, D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE);
    ID2D1DCRenderTarget *target = nullptr;
    if (FAILED(factory->CreateDCRenderTarget(&props, &target)) || !target) return;
    RECT bind = client;
    if (FAILED(target->BindDC(dc, &bind))) {
        target->Release();
        return;
    }
    target->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    ID2D1SolidColorBrush *ink = nullptr;
    ID2D1SolidColorBrush *soft = nullptr;
    ID2D1SolidColorBrush *wash = nullptr;
    ID2D1SolidColorBrush *accent = nullptr;
    target->CreateSolidColorBrush(D2D1::ColorF(0.13f, 0.13f, 0.13f), &ink);
    target->CreateSolidColorBrush(D2D1::ColorF(0.62f, 0.62f, 0.62f), &soft);
    target->CreateSolidColorBrush(D2D1::ColorF(0.945f, 0.945f, 0.945f), &wash);
    target->CreateSolidColorBrush(D2D1::ColorF(0x07C160), &accent);
    if (!ink || !soft || !wash || !accent) {
        if (ink) ink->Release();
        if (soft) soft->Release();
        if (wash) wash->Release();
        if (accent) accent->Release();
        target->Release();
        return;
    }
    const float weight = 1.75f;
    const float height = static_cast<float>(client.bottom - client.top);
    const float midY = height / 2.0f;
    int shown[8]{};
    const int shownCount = ShownSlots(shown, 8);
    auto line = [&](float x1, float y1, float x2, float y2, ID2D1Brush *brush, float stroke) {
        target->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), brush, stroke, round);
    };
    auto disk = [&](float x, float y, float radius, ID2D1Brush *brush, bool fill, float stroke) {
        const D2D1_ELLIPSE dot = D2D1::Ellipse(D2D1::Point2F(x, y), radius, radius);
        if (fill) target->FillEllipse(dot, brush);
        else target->DrawEllipse(dot, brush, stroke, round);
    };
    auto mark = [&](const wchar_t *text, float cx, float cy) {
        IDWriteTextFormat *format = nullptr;
        if (FAILED(writer->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 30.0f, L"zh-CN", &format)) || !format) return;
        format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        IDWriteTextLayout *layout = nullptr;
        if (FAILED(writer->CreateTextLayout(text, static_cast<UINT32>(wcslen(text)), format, 48.0f, 48.0f, &layout)) || !layout) {
            format->Release();
            return;
        }
        DWRITE_OVERHANG_METRICS overhang{};
        layout->GetOverhangMetrics(&overhang);
        const float layoutLeft = cx - 24.0f;
        const float layoutTop = cy - 24.0f;
        const float inkTop = layoutTop - overhang.top;
        const float inkBottom = layoutTop + 48.0f + overhang.bottom;
        const float inkLeft = layoutLeft - overhang.left;
        const float inkRight = layoutLeft + 48.0f + overhang.right;
        const float shiftX = cx - (inkLeft + inkRight) * 0.5f;
        const float shiftY = cy - (inkTop + inkBottom) * 0.5f;
        target->DrawTextLayout(D2D1::Point2F(layoutLeft + shiftX, layoutTop + shiftY), layout, ink, D2D1_DRAW_TEXT_OPTIONS_NONE);
        layout->Release();
        format->Release();
    };
    target->BeginDraw();
    const float unit = height / 34.0f;
    const float grip = static_cast<float>(UiGrip());
    const float dot = 1.15f * unit;
    const float gap = 4.2f * unit;
    ID2D1Brush *gripInk = g_hoverSlot == 0 ? static_cast<ID2D1Brush *>(ink) : static_cast<ID2D1Brush *>(soft);
    for (int i = 0; i < 3; ++i) {
        const float along = (i - 1) * gap;
        if (g_vertical) {
            disk(midY - gap * 0.55f, grip * 0.5f + along, dot, gripInk, true, weight);
            disk(midY + gap * 0.55f, grip * 0.5f + along, dot, gripInk, true, weight);
        } else {
            disk(grip * 0.5f - gap * 0.55f, midY + along, dot, gripInk, true, weight);
            disk(grip * 0.5f + gap * 0.55f, midY + along, dot, gripInk, true, weight);
        }
    }
    for (int i = 0; i < shownCount; ++i) {
        const float cx = g_vertical ? static_cast<float>(client.right - client.left) / 2.0f : UiGrip() + i * UiIcon() + UiIcon() / 2.0f;
        const float cy = g_vertical ? UiGrip() + i * UiIcon() + UiIcon() / 2.0f : midY;
        const int slot = shown[i];
        if (g_hoverSlot == slot) {
            const float hx = static_cast<float>(UiIcon()) * 0.46f;
            const float hy = height * 0.42f;
            const D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(D2D1::RectF(cx - hx, cy - hy, cx + hx, cy + hy), hy, hy);
            target->FillRoundedRectangle(pill, wash);
        }
        const float fit = static_cast<float>(UiIcon()) / 56.0f;
        const float scale = (slot >= 5 ? 1.95f : 1.0f) * (fit > 0.6f ? fit : 0.6f);
        target->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, D2D1::Point2F(cx, cy)));
        auto moon = [&]() {
            const float R = 15.4f;
            const float r = 13.7f;
            const float d = 9.1f;
            const float ox = cx + 3.8f;
            const float a = (R * R - r * r + d * d) / (2.0f * d);
            const float under = R * R - a * a;
            const float h = std::sqrt(under > 0 ? under : 0);
            const D2D1_POINT_2F top{ox + a, cy - h};
            const D2D1_POINT_2F bottom{ox + a, cy + h};
            ID2D1PathGeometry *path = nullptr;
            if (FAILED(factory->CreatePathGeometry(&path)) || !path) return;
            ID2D1GeometrySink *sink = nullptr;
            if (SUCCEEDED(path->Open(&sink)) && sink) {
                sink->BeginFigure(top, D2D1_FIGURE_BEGIN_FILLED);
                sink->AddArc(D2D1::ArcSegment(bottom, D2D1::SizeF(R, R), 0, D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE, D2D1_ARC_SIZE_LARGE));
                sink->AddArc(D2D1::ArcSegment(top, D2D1::SizeF(r, r), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                sink->Release();
                target->FillGeometry(path, ink);
            }
            path->Release();
        };
        auto sun = [&]() {
            disk(cx, cy, 9.0f, ink, true, weight);
            for (int ray = 0; ray < 8; ++ray) {
                const float angle = ray * 3.14159265f / 4.0f;
                line(cx + std::cos(angle) * 11.6f, cy + std::sin(angle) * 11.6f, cx + std::cos(angle) * 15.6f, cy + std::sin(angle) * 15.6f, ink, 2.5f);
            }
        };
        auto strokeTo = [&](float x1, float y1, float mx, float my, float x2, float y2, float stroke) {
            ID2D1PathGeometry *path = nullptr;
            if (FAILED(factory->CreatePathGeometry(&path)) || !path) return;
            ID2D1GeometrySink *sink = nullptr;
            if (SUCCEEDED(path->Open(&sink)) && sink) {
                sink->BeginFigure(D2D1::Point2F(x1, y1), D2D1_FIGURE_BEGIN_HOLLOW);
                sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(mx, my), D2D1::Point2F(x2, y2)));
                sink->EndFigure(D2D1_FIGURE_END_OPEN);
                sink->Close();
                sink->Release();
                target->DrawGeometry(path, ink, stroke, round);
            }
            path->Release();
        };
        if (slot == 1) {
            const wchar_t *label = L"中";
            if (g_handler && g_handler->EnglishMode()) label = L"英";
            else if (g_wubi) label = L"五";
            else if (g_handler && g_handler->TraditionalMode()) label = L"繁";
            mark(label, cx, cy);
        } else if (slot == 2) {
            if (g_cnPunct) {
                disk(cx - 8.6f, cy - 8.8f, 5.5f, ink, false, 2.0f);
                disk(cx + 6.8f, cy + 1.4f, 4.6f, ink, true, 2.0f);
                strokeTo(cx + 5.0f, cy + 5.3f, cx + 5.6f, cy + 10.2f, cx - 0.5f, cy + 14.6f, 2.8f);
            } else {
                disk(cx - 8.0f, cy - 8.0f, 3.9f, ink, true, 2.0f);
                strokeTo(cx + 9.0f, cy - 1.6f, cx + 5.5f, cy + 5.6f, cx + 0.7f, cy + 13.8f, 3.6f);
            }
        } else if (slot == 3) {
            if (g_fullWidth) sun();
            else moon();
        } else if (slot == 4) {
            mark(g_handler && g_handler->TraditionalMode() ? L"繁" : L"简", cx, cy);
        } else if (slot == 5) {
            for (int row = 0; row < 2; ++row) {
                for (int col = 0; col < 2; ++col) {
                    const float x = cx - 4.2f + col * 8.4f;
                    const float y = cy - 4.2f + row * 8.4f;
                    const D2D1_ROUNDED_RECT cell = D2D1::RoundedRect(D2D1::RectF(x - 2.3f, y - 2.3f, x + 2.3f, y + 2.3f), 1.2f, 1.2f);
                    target->FillRoundedRectangle(cell, ink);
                }
            }
        } else if (slot == 6) {
            disk(cx, cy, 8.05f, ink, false, 1.55f);
            disk(cx - 2.7f, cy - 1.7f, 1.05f, ink, true, weight);
            disk(cx + 2.7f, cy - 1.7f, 1.05f, ink, true, weight);
            strokeTo(cx - 3.5f, cy + 1.55f, cx, cy + 5.3f, cx + 3.5f, cy + 1.55f, 1.55f);
        } else if (slot == 7) {
            ID2D1PathGeometry *gear = nullptr;
            if (SUCCEEDED(factory->CreatePathGeometry(&gear)) && gear) {
                ID2D1GeometrySink *sink = nullptr;
                if (SUCCEEDED(gear->Open(&sink)) && sink) {
                    const int teeth = 8;
                    const int samples = 80;
                    const float mid = 6.35f;
                    const float amp = 1.7f;
                    auto radiusAt = [&](float turn) {
                        const float lobe = std::cos(teeth * turn);
                        const float shaped = lobe >= 0 ? std::pow(lobe, 0.55f) : -std::pow(-lobe, 1.35f);
                        return mid + amp * shaped;
                    };
                    const float first = radiusAt(0);
                    sink->BeginFigure(D2D1::Point2F(cx, cy - first), D2D1_FIGURE_BEGIN_HOLLOW);
                    for (int step = 1; step <= samples; ++step) {
                        const float turn = step * 6.2831853f / samples;
                        const float radius = radiusAt(turn);
                        sink->AddLine(D2D1::Point2F(cx + std::sin(turn) * radius, cy - std::cos(turn) * radius));
                    }
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    sink->Release();
                    target->DrawGeometry(gear, ink, 1.45f, round);
                }
                gear->Release();
            }
            disk(cx, cy, 2.45f, ink, false, 1.45f);
        } else if (slot == 8) {
            line(cx - 5.2f, cy - 5.2f, cx + 5.2f, cy + 5.2f, ink, 1.6f);
            line(cx + 5.2f, cy - 5.2f, cx - 5.2f, cy + 5.2f, ink, 1.6f);
        }
        target->SetTransform(D2D1::Matrix3x2F::Identity());
    }
    target->EndDraw();
    if (ink) ink->Release();
    if (soft) soft->Release();
    if (wash) wash->Release();
    if (accent) accent->Release();
    target->Release();
}

void PlaceByCandidate(HWND panel, int width, int height) {
    if (!panel) return;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int maxW = (work.right - work.left) * 92 / 100;
    const int maxH = (work.bottom - work.top) * 84 / 100;
    if (maxW > 200 && width > maxW) width = maxW;
    if (maxH > 160 && height > maxH) height = maxH;
    RECT anchor{};
    if (g_lastText.bottom > g_lastText.top + 4 && g_lastText.left > 8) anchor = g_lastText;
    else if (g_candidates && IsWindowVisible(g_candidates)) GetWindowRect(g_candidates, &anchor);
    else if (g_toolbar) GetWindowRect(g_toolbar, &anchor);
    int x = anchor.left > 0 ? anchor.left : work.left + 16;
    int y = (anchor.bottom > 0 ? anchor.bottom : work.bottom / 2) + g_fontSize + 48;
    if (y + height > work.bottom - 8) y = (anchor.top > 0 ? anchor.top : work.top + 8) - height - 8;
    if (x + width > work.right - 8) x = work.right - width - 8;
    if (x < work.left + 8) x = work.left + 8;
    if (y < work.top + 4) y = work.bottom - height - 8;
    SetWindowPos(panel, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(panel, nullptr, TRUE);
}

constexpr int HitNone = 0;
constexpr int HitNav = 1;
constexpr int HitClose = 2;
constexpr int HitInput = 3;
constexpr int HitSlide = 4;
constexpr int HitHot = 5;
constexpr int HitClip = 6;
constexpr int HitBar = 7;
constexpr int HitTile = 8;
constexpr int HitVertical = 9;
constexpr int HitPhrase = 10;
constexpr int HitScheme = 11;
constexpr int HitClipClear = 12;

const wchar_t *kSpoken[] = {
    L"你好", L"谢谢", L"早上好", L"再见",
    L"在吗", L"好的", L"收到", L"没问题",
    L"不知道", L"知道了", L"怎么了", L"为什么",
    L"不好意思", L"对不起", L"没关系", L"不客气",
    L"辛苦了", L"麻烦你", L"请问", L"等一下",
    L"马上到", L"稍等", L"一会儿见", L"晚安",
};
constexpr int kSpokenCount = sizeof(kSpoken) / sizeof(kSpoken[0]);

int PhraseTotal() {
    return kSpokenCount + static_cast<int>(g_userPhrases.size()) + 1;
}

int PhraseSpan() {
    const int rows = (PhraseTotal() + 3) / 4;
    return S(108) + rows * (S(62) + S(14));
}

void ClampPhraseScroll() {
    int maxScroll = PhraseSpan() - (kSetH - S(16));
    if (maxScroll < 0) maxScroll = 0;
    if (g_phraseScroll < 0) g_phraseScroll = 0;
    if (g_phraseScroll > maxScroll) g_phraseScroll = maxScroll;
}

bool ChipVisible(RECT chip) {
    return chip.bottom > S(100) && chip.top < kSetH - S(8);
}

RECT PhraseChip(int index) {
    const int cols = 4;
    const int gap = S(14);
    const int left0 = kNavW + S(28);
    const int width = (kSetW - S(28) - left0 - gap * (cols - 1)) / cols;
    const int col = index % cols;
    const int row = index / cols;
    const int top = S(108) + row * (S(62) + gap) - g_phraseScroll;
    const int x = left0 + col * (width + gap);
    return {x, top, x + width, top + S(60)};
}

RECT ClipClearBox() {
    return {kSetW - S(150), S(64), kSetW - S(86), S(98)};
}

void AddUserPhrase(const std::wstring &text, const std::wstring &code) {
    if (text.empty()) return;
    for (size_t i = 0; i < g_userPhrases.size(); ++i) {
        if (g_userPhrases[i] == text && (i >= g_userCodes.size() || g_userCodes[i] == code)) return;
    }
    g_userPhrases.push_back(text);
    g_userCodes.push_back(code);
    SaveUserPhrases();
    if (!code.empty()) AppendCustomLine(code, text);
    ClampPhraseScroll();
}

void DeleteUserPhrase(int index) {
    if (index < 0 || index >= static_cast<int>(g_userPhrases.size())) return;
    const std::wstring code = index < static_cast<int>(g_userCodes.size()) ? g_userCodes[index] : L"";
    const std::wstring text = g_userPhrases[index];
    g_userPhrases.erase(g_userPhrases.begin() + index);
    if (index < static_cast<int>(g_userCodes.size())) g_userCodes.erase(g_userCodes.begin() + index);
    SaveUserPhrases();
    if (!code.empty()) RemoveCustomLine(code, text);
    ClampPhraseScroll();
}

LRESULT CALLBACK PhraseBoxProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_COMMAND) {
        const int id = LOWORD(wParam);
        if (id == 2) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (id == 1) {
            wchar_t phrase[80]{};
            wchar_t code[32]{};
            GetWindowTextW(GetDlgItem(hwnd, 101), phrase, 80);
            GetWindowTextW(GetDlgItem(hwnd, 102), code, 32);
            std::wstring text = phrase;
            std::wstring abbr = code;
            while (!text.empty() && text.back() == L' ') text.pop_back();
            while (!text.empty() && text.front() == L' ') text.erase(text.begin());
            for (wchar_t &ch : abbr) {
                if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
            }
            bool codeOk = abbr.empty();
            if (!abbr.empty() && abbr.size() <= 16) {
                codeOk = true;
                for (wchar_t ch : abbr) {
                    if (!((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9'))) codeOk = false;
                }
            }
            if (text.empty() || !codeOk) {
                SetWindowTextW(hwnd, text.empty() ? L"先写上要添加的话" : L"缩写只能用字母和数字");
                return 0;
            }
            AddUserPhrase(text, abbr);
            DestroyWindow(hwnd);
            if (g_settings) InvalidateRect(g_settings, nullptr, FALSE);
            return 0;
        }
    }
    if (msg == WM_KEYDOWN && wParam == VK_ESCAPE) {
        DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY) {
        g_phraseBox = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void OpenPhraseBox() {
    static bool ready = false;
    if (!ready) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = PhraseBoxProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        cls.lpszClassName = L"TRIME.PhraseBox";
        RegisterClassW(&cls);
        ready = true;
    }
    if (g_phraseBox && IsWindow(g_phraseBox)) {
        SetForegroundWindow(g_phraseBox);
        return;
    }
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = 420;
    const int height = 230;
    const int x = work.left + ((work.right - work.left) - width) / 2;
    const int y = work.top + ((work.bottom - work.top) - height) / 2;
    g_phraseBox = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"TRIME.PhraseBox", L"添加常用语", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, x, y, width, height, g_settings, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!g_phraseBox) return;
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    auto labeled = [&](const wchar_t *title, int id, int top) {
        HWND label = CreateWindowExW(0, L"STATIC", title, WS_CHILD | WS_VISIBLE, 18, top, 380, 22, g_phraseBox, nullptr, GetModuleHandleW(nullptr), nullptr);
        HWND edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 18, top + 24, 380, 28, g_phraseBox, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return edit;
    };
    labeled(L"要写入的话", 101, 12);
    labeled(L"缩写，可以不填。填了以后打这个拼音就能出", 102, 78);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"添加", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 210, 156, 88, 32, g_phraseBox, reinterpret_cast<HMENU>(1), GetModuleHandleW(nullptr), nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE, 308, 156, 88, 32, g_phraseBox, reinterpret_cast<HMENU>(2), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(ok, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SendMessageW(cancel, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SetForegroundWindow(g_phraseBox);
    SetFocus(GetDlgItem(g_phraseBox, 101));
}

struct SetHit {
    int kind = HitNone;
    int index = -1;
};

void FillRound(HDC dc, RECT rect, int radius, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void WhiteCard(HDC dc, RECT rect) {
    const int radius = S(28);
    RECT shadow = rect;
    OffsetRect(&shadow, 0, S(8));
    FillRound(dc, shadow, radius, RGB(196, 224, 208));
    FillRound(dc, rect, radius, kCard);
}

void DrawSwitch(HDC dc, RECT rect, bool on) {
    const int height = rect.bottom - rect.top;
    FillRound(dc, rect, height, on ? kAccent : RGB(220, 220, 224));
    const int knob = height - 4;
    const int x = on ? rect.right - 2 - knob : rect.left + 2;
    const int y = rect.top + 2;
    HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Ellipse(dc, x, y, x + knob, y + knob);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawCheck(HDC dc, int cx, int cy, bool on) {
    RECT box{cx - 9, cy - 9, cx + 9, cy + 9};
    if (on) {
        FillRound(dc, box, 8, kAccent);
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
        HGDIOBJ old = SelectObject(dc, pen);
        MoveToEx(dc, cx - 5, cy, nullptr);
        LineTo(dc, cx - 1, cy + 4);
        LineTo(dc, cx + 5, cy - 4);
        SelectObject(dc, old);
        DeleteObject(pen);
    } else {
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(206, 206, 210));
        HGDIOBJ old = SelectObject(dc, pen);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, box.left, box.top, box.right, box.bottom, 8, 8);
        SelectObject(dc, old);
        DeleteObject(pen);
    }
}

RECT SwitchBox(RECT row) {
    const int width = S(62);
    const int height = S(34);
    const int cy = (row.top + row.bottom) / 2;
    return {row.right - S(18) - width, cy - height / 2, row.right - S(18), cy + height / 2};
}

RECT NavRect(int index) {
    const int top = S(108);
    const int height = S(64);
    const int gap = S(10);
    return {S(28), top + index * (height + gap), kNavW - S(16), top + index * (height + gap) + height};
}

RECT CloseBox() {
    const int size = S(46);
    return {kSetW - S(26) - size, S(24), kSetW - S(26), S(24) + size};
}

RECT FontCard() {
    return {kNavW + S(28), S(108), kSetW - S(28), S(108) + S(108)};
}

void FontTrack(RECT card, int &left, int &right, int &y) {
    left = card.left + S(188);
    right = card.right - S(96);
    y = (card.top + card.bottom) / 2;
}

RECT SchemeCard() {
    RECT font = FontCard();
    return {font.left, font.bottom + S(12), font.right, font.bottom + S(12) + S(78)};
}

void SchemeParts(RECT &py, RECT &wb, RECT &autoRow) {
    RECT card = SchemeCard();
    const int h = S(40);
    const int y = (card.top + card.bottom - h) / 2;
    const int autoW = S(188);
    autoRow = {card.right - S(16) - autoW, card.top + S(10), card.right - S(14), card.bottom - S(10)};
    const int left = card.left + S(128);
    const int right = autoRow.left - S(14);
    const int gap = S(10);
    int width = right - left - gap;
    if (width < S(120)) width = S(120);
    width /= 2;
    py = {left, y, left + width, y + h};
    wb = {left + width + gap, y, left + width + gap + width, y + h};
}

RECT InputCard(int column) {
    RECT scheme = SchemeCard();
    const int left = kNavW + S(28);
    const int edge = kSetW - S(28);
    const int gap = S(18);
    const int width = (edge - left - gap) / 2;
    const int x = column == 0 ? left : left + width + gap;
    const int top = scheme.bottom + S(12);
    const int head = S(64);
    int rowH = S(76);
    const int room = kSetH - S(20) - top - head - S(12);
    if (rowH * 4 > room && room > 0) rowH = room / 4;
    if (rowH < S(44) && room >= S(44) * 4) rowH = S(44);
    return {x, top, x + width, top + head + rowH * 4 + S(8)};
}

RECT InputRow(int index) {
    const int column = index < 4 ? 0 : 1;
    const int row = index % 4;
    RECT card = InputCard(column);
    const int head = S(64);
    const int inner = card.bottom - card.top - head - S(16);
    const int rowH = inner > 0 ? inner / 4 : S(72);
    return {card.left + S(12), card.top + head + row * rowH, card.right - S(12), card.top + head + (row + 1) * rowH};
}

void KeyLayout(RECT card[4], RECT row[12]) {
    const int left = kNavW + S(28);
    const int edge = kSetW - S(28);
    const int gap = S(18);
    const int colW = (edge - left - gap) / 2;
    const int x1 = left + colW + gap;
    const int head = S(56);
    const int top = S(108);
    const int bottom = kSetH - S(20);
    int rowH = S(68);
    const int need = head * 2 + rowH * 6 + gap;
    const int room = bottom - top;
    if (need > room && room > head * 2 + gap) rowH = (room - gap - head * 2) / 6;
    if (rowH < S(40)) rowH = S(40);
    const int chinese = head + 2 * rowH;
    const int paging = head + 4 * rowH;
    const int state = head + 3 * rowH;
    const int pick = head + 3 * rowH;
    card[0] = {left, top, left + colW, top + chinese};
    card[1] = {left, top + chinese + gap, left + colW, top + chinese + gap + paging};
    card[2] = {x1, top, x1 + colW, top + state};
    card[3] = {x1, top + state + gap, x1 + colW, top + state + gap + pick};
    auto place = [&](int which, int begin, int count) {
        int y = card[which].top + head;
        for (int i = 0; i < count; ++i) row[begin + i] = {card[which].left + S(10), y, card[which].right - S(10), y + rowH}, y += rowH;
    };
    place(0, 0, 2);
    place(1, 5, 4);
    place(2, 2, 3);
    place(3, 9, 3);
}

RECT BarCard() {
    return {kNavW + S(28), S(108), kSetW - S(28), S(108) + S(210)};
}

RECT TileRect(int index) {
    const int left = kNavW + S(28);
    const int gap = S(14);
    const int width = (kSetW - S(28) - left - gap * 4) / 5;
    const int x = left + index * (width + gap);
    RECT bar = BarCard();
    return {x, bar.bottom + S(18), x + width, bar.bottom + S(18) + S(168)};
}

RECT VerticalCard() {
    RECT tile = TileRect(0);
    return {kNavW + S(28), tile.bottom + S(18), kSetW - S(28), tile.bottom + S(18) + S(84)};
}

RECT ClipCard() {
    return {kNavW + S(28), S(108), kSetW - S(28), kSetH - S(28)};
}

RECT ClipRow(int index) {
    RECT card = ClipCard();
    const int inner = card.bottom - card.top - S(24);
    int rowH = inner / 8;
    if (rowH < 28) rowH = 28;
    return {card.left + S(12), card.top + S(12) + index * rowH, card.right - S(12), card.top + S(12) + (index + 1) * rowH};
}

void DrawNavIcon(HDC dc, int x, int y, int page, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 2, color);
    HGDIOBJ old = SelectObject(dc, pen);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    if (page == 0) {
        for (int i = 0; i < 3; ++i) {
            MoveToEx(dc, x - 7, y - 5 + i * 5, nullptr);
            LineTo(dc, x + 8, y - 5 + i * 5);
        }
    } else if (page == 1) {
        RoundRect(dc, x - 8, y - 6, x + 9, y + 7, 4, 4);
        MoveToEx(dc, x - 3, y, nullptr);
        LineTo(dc, x + 4, y);
    } else if (page == 2) {
        RoundRect(dc, x - 8, y - 6, x + 8, y + 3, 6, 6);
        MoveToEx(dc, x - 2, y + 3, nullptr);
        LineTo(dc, x - 6, y + 8);
    } else if (page == 3) {
        RoundRect(dc, x - 6, y - 7, x + 7, y + 8, 3, 3);
        MoveToEx(dc, x - 3, y - 7, nullptr);
        LineTo(dc, x + 4, y - 7);
    } else {
        for (int i = 0; i < 4; ++i) {
            const int cx = x - 6 + (i % 2) * 11;
            const int cy = y - 6 + (i / 2) * 11;
            Rectangle(dc, cx - 3, cy - 3, cx + 4, cy + 4);
        }
    }
    SelectObject(dc, old);
    DeleteObject(pen);
}

const wchar_t *SlotMark(int slot) {
    if (slot == 1) {
        if (g_handler && g_handler->EnglishMode()) return L"英";
        if (g_wubi) return L"五";
        if (g_handler && g_handler->TraditionalMode()) return L"繁";
        return L"中";
    }
    if (slot == 2) return L"。";
    if (slot == 3) return g_fullWidth ? L"全" : L"半";
    if (slot == 4) return g_handler && g_handler->TraditionalMode() ? L"繁" : L"简";
    if (slot == 6) return L"☺";
    return L"设";
}

SetHit HitSettings(int x, int y) {
    POINT point{x, y};
    SetHit hit;
    RECT close = CloseBox();
    if (PtInRect(&close, point)) return {HitClose, 0};
    for (int i = 0; i < 5; ++i) {
        RECT nav = NavRect(i);
        if (PtInRect(&nav, point)) return {HitNav, i};
    }
    if (g_setPage == 0) {
        RECT py{};
        RECT wb{};
        RECT autoRow{};
        SchemeParts(py, wb, autoRow);
        if (PtInRect(&py, point)) return {HitScheme, 0};
        if (PtInRect(&wb, point)) return {HitScheme, 1};
        if (PtInRect(&autoRow, point)) return {HitScheme, 2};
        for (int i = 0; i < 8; ++i) {
            RECT row = InputRow(i);
            if (PtInRect(&row, point)) return {HitInput, i};
        }
        RECT font = FontCard();
        int trackLeft = 0;
        int trackRight = 0;
        int trackY = 0;
        FontTrack(font, trackLeft, trackRight, trackY);
        RECT track{trackLeft - S(16), trackY - S(22), trackRight + S(16), trackY + S(22)};
        if (PtInRect(&track, point)) return {HitSlide, 0};
    } else if (g_setPage == 1) {
        RECT row[12]{};
        RECT card[4]{};
        KeyLayout(card, row);
        for (int i = 0; i < 12; ++i) {
            if (PtInRect(&row[i], point)) return {HitHot, i};
        }
    } else if (g_setPage == 2) {
        const int total = PhraseTotal();
        for (int i = 0; i < total; ++i) {
            RECT chip = PhraseChip(i);
            if (ChipVisible(chip) && PtInRect(&chip, point)) return {HitPhrase, i};
        }
    } else if (g_setPage == 3) {
        if (!g_clipItems.empty() && PtInRect(&ClipClearBox(), point)) return {HitClipClear, 0};
        const int count = static_cast<int>(g_clipItems.size() < 8 ? g_clipItems.size() : 8);
        for (int i = 0; i < count; ++i) {
            RECT row = ClipRow(i);
            if (PtInRect(&row, point)) return {HitClip, i};
        }
    } else {
        RECT card = BarCard();
        RECT toggle{card.left, card.top, card.right, card.top + 58};
        if (PtInRect(&toggle, point)) return {HitBar, 0};
        for (int i = 0; i < 5; ++i) {
            RECT tile = TileRect(i);
            if (PtInRect(&tile, point)) return {HitTile, i};
        }
        RECT vertical = VerticalCard();
        if (PtInRect(&vertical, point)) return {HitVertical, 0};
    }
    return hit;
}

void ApplySettings(HWND hwnd, SetHit hit) {
    if (hit.kind == HitClose) {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    if (hit.kind == HitNav) {
        g_setPage = hit.index;
        g_phraseScroll = 0;
        if (hit.index == 2) LoadUserPhrases();
        if (hit.index == 3) {
            LoadClipItems();
            CaptureClipboard();
        }
        return;
    }
    if (hit.kind == HitScheme && g_handler) {
        if (hit.index == 0) g_handler->ToggleGrammarGroup("scheme=py");
        else if (hit.index == 1) g_handler->ToggleGrammarGroup("scheme=wb");
        else g_handler->ToggleGrammarGroup("wubiAuto");
        return;
    }
    if (hit.kind == HitInput && g_handler) {
        const char *ids[] = {"cnPunct", "fullWidth", "predict", "learn", "mixEn", "custom", "fuzzy", "fix"};
        if (hit.index >= 0 && hit.index < 8) g_handler->ToggleGrammarGroup(ids[hit.index]);
        return;
    }
    if (hit.kind == HitHot && hit.index >= 0 && hit.index < 12 && kItems[hit.index + 4].flag) {
        *kItems[hit.index + 4].flag = !*kItems[hit.index + 4].flag;
        SaveHotkeys();
        return;
    }
    if (hit.kind == HitPhrase && hit.index >= 0) {
        if (hit.index < kSpokenCount && g_handler) {
            g_handler->CommitText(kSpoken[hit.index]);
            ShowWindow(hwnd, SW_HIDE);
        } else if (hit.index < kSpokenCount + static_cast<int>(g_userPhrases.size()) && g_handler) {
            g_handler->CommitText(g_userPhrases[hit.index - kSpokenCount]);
            ShowWindow(hwnd, SW_HIDE);
        } else if (hit.index == PhraseTotal() - 1) OpenPhraseBox();
        return;
    }
    if (hit.kind == HitClipClear) {
        g_clipItems.clear();
        SaveClipItems();
        return;
    }
    if (hit.kind == HitClip && g_handler && hit.index >= 0 && hit.index < static_cast<int>(g_clipItems.size())) {
        g_handler->CommitText(g_clipItems[hit.index]);
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    if (hit.kind == HitBar) {
        g_barHidden = !g_barHidden;
        SaveBarHidden();
        RefreshBar();
        return;
    }
    if (hit.kind == HitTile) {
        bool *flags[] = {&g_showMode, &g_showPunct, &g_showWidth, &g_showScript, &g_showEmoji};
        if (hit.index >= 0 && hit.index < 5) {
            *flags[hit.index] = !*flags[hit.index];
            SaveBarConfig();
            RefreshBar();
        }
        return;
    }
    if (hit.kind == HitVertical) {
        g_vertical = !g_vertical;
        SaveBarConfig();
        RefreshBar();
    }
}

void PaintSettings(HDC dc, RECT rect) {
    const wchar_t *pages[] = {L"输入", L"快捷键", L"常用语", L"剪贴板", L"工具栏"};
    const wchar_t *subs[] = {L"拼音、五笔和日常输入习惯", L"切换、翻页和选词", L"点一下写入，右键删掉自己加的", L"复制后出现在这里，点一下贴上", L"桌面上的那一排按钮"};
    HBRUSH paper = CreateSolidBrush(kPaper);
    FillRect(dc, &rect, paper);
    DeleteObject(paper);
    RECT navCard{S(16), S(16), kNavW - S(8), rect.bottom - S(16)};
    WhiteCard(dc, navCard);
    SetBkMode(dc, TRANSPARENT);
    const int titlePx = S(34) < 28 ? 28 : S(34);
    const int namePx = S(22) < 18 ? 18 : S(22);
    const int smallPx = S(16) < 15 ? 15 : S(16);
    const int markPx = S(26) < 20 ? 20 : S(26);
    HFONT titleFont = CreateFontW(titlePx, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT nameFont = CreateFontW(namePx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT smallFont = CreateFontW(smallPx, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT markFont = CreateFontW(markPx, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ oldFont = SelectObject(dc, nameFont);

    const int logoSize = S(52);
    HBRUSH accent = CreateSolidBrush(kAccent);
    HPEN accentPen = CreatePen(PS_SOLID, 1, kAccent);
    HGDIOBJ oldBrush = SelectObject(dc, accent);
    HGDIOBJ oldAccentPen = SelectObject(dc, accentPen);
    Ellipse(dc, S(32), S(32), S(32) + logoSize, S(32) + logoSize);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldAccentPen);
    DeleteObject(accent);
    DeleteObject(accentPen);
    SelectObject(dc, markFont);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT logo{S(32), S(32), S(32) + logoSize, S(32) + logoSize};
    DrawTextW(dc, L"T", -1, &logo, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, nameFont);
    SetTextColor(dc, kInk);
    RECT brand{S(32) + logoSize + S(12), S(32), kNavW - S(20), S(32) + logoSize};
    DrawTextW(dc, L"TR智输入", -1, &brand, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    for (int i = 0; i < 5; ++i) {
        RECT item = NavRect(i);
        const bool selected = i == g_setPage;
        const bool hover = g_setHoverKind == HitNav && g_setHoverIndex == i;
        if (selected) FillRound(dc, item, S(18), kAccent);
        else if (hover) FillRound(dc, item, S(18), kAccentSoft);
        DrawNavIcon(dc, item.left + S(28), (item.top + item.bottom) / 2, i, selected ? RGB(255, 255, 255) : RGB(70, 64, 58));
        RECT label{item.left + S(52), item.top, item.right - S(12), item.bottom};
        SetTextColor(dc, selected ? RGB(255, 255, 255) : kInk);
        DrawTextW(dc, pages[i], -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }

    const bool closeHover = g_setHoverKind == HitClose;
    RECT box = CloseBox();
    FillRound(dc, box, S(16), closeHover ? kAccentSoft : kCard);
    HPEN cross = CreatePen(PS_SOLID, 2, RGB(90, 82, 74));
    HGDIOBJ oldPen = SelectObject(dc, cross);
    const int cx = (box.left + box.right) / 2;
    const int cy = (box.top + box.bottom) / 2;
    const int arm = S(7);
    MoveToEx(dc, cx - arm, cy - arm, nullptr);
    LineTo(dc, cx + arm, cy + arm);
    MoveToEx(dc, cx + arm, cy - arm, nullptr);
    LineTo(dc, cx - arm, cy + arm);
    SelectObject(dc, oldPen);
    DeleteObject(cross);

    SelectObject(dc, titleFont);
    SetTextColor(dc, kInk);
    RECT pageTitle{kNavW + S(28), S(18), box.left - S(12), S(18) + S(42)};
    DrawTextW(dc, pages[g_setPage], -1, &pageTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, smallFont);
    SetTextColor(dc, kMuted);
    RECT pageSub{kNavW + S(30), S(60), box.left - S(12), S(100)};
    DrawTextW(dc, subs[g_setPage], -1, &pageSub, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    auto hoverRow = [&](int kind, int index, RECT row) {
        if (g_setHoverKind == kind && g_setHoverIndex == index) FillRound(dc, row, S(16), kAccentSoft);
    };

    if (g_setPage == 0) {
        RECT fontCard = FontCard();
        WhiteCard(dc, fontCard);
        SelectObject(dc, nameFont);
        SetTextColor(dc, kInk);
        RECT fontName{fontCard.left + S(28), fontCard.top, fontCard.left + S(170), fontCard.bottom};
        DrawTextW(dc, L"候选字号", -1, &fontName, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        int trackLeft = 0;
        int trackRight = 0;
        int trackY = 0;
        FontTrack(fontCard, trackLeft, trackRight, trackY);
        HPEN track = CreatePen(PS_SOLID, S(6), RGB(230, 224, 216));
        oldPen = SelectObject(dc, track);
        MoveToEx(dc, trackLeft, trackY, nullptr);
        LineTo(dc, trackRight, trackY);
        SelectObject(dc, oldPen);
        DeleteObject(track);
        const int thumb = trackLeft + (g_fontSize - 12) * (trackRight - trackLeft) / 20;
        const int knob = S(11);
        HBRUSH thumbBrush = CreateSolidBrush(kAccent);
        SelectObject(dc, thumbBrush);
        SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, thumb - knob, trackY - knob, thumb + knob, trackY + knob);
        DeleteObject(thumbBrush);
        wchar_t sizeText[8]{};
        if (g_fontAuto) wcscpy_s(sizeText, L"自动");
        else swprintf_s(sizeText, L"%d", g_fontSize);
        SelectObject(dc, titleFont);
        SetTextColor(dc, kInk);
        RECT sizeBox{fontCard.right - S(84), fontCard.top, fontCard.right - S(24), fontCard.bottom};
        DrawTextW(dc, sizeText, -1, &sizeBox, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        RECT scheme = SchemeCard();
        WhiteCard(dc, scheme);
        SelectObject(dc, nameFont);
        SetTextColor(dc, kInk);
        RECT schemeName{scheme.left + S(22), scheme.top, scheme.left + S(124), scheme.bottom};
        DrawTextW(dc, L"输入方案", -1, &schemeName, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        RECT py{};
        RECT wb{};
        RECT autoRow{};
        SchemeParts(py, wb, autoRow);
        const wchar_t *schemeNames[] = {L"拼音", L"五笔"};
        RECT schemePills[] = {py, wb};
        const bool schemeOn[] = {!g_wubi, g_wubi};
        for (int i = 0; i < 2; ++i) {
            FillRound(dc, schemePills[i], S(16), schemeOn[i] ? kAccent : kCard);
            HPEN edge = CreatePen(PS_SOLID, schemeOn[i] ? 2 : 1, schemeOn[i] ? kAccent : RGB(214, 206, 196));
            HGDIOBJ oldEdge = SelectObject(dc, edge);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, schemePills[i].left, schemePills[i].top, schemePills[i].right, schemePills[i].bottom, S(16), S(16));
            SelectObject(dc, oldEdge);
            DeleteObject(edge);
            SetTextColor(dc, schemeOn[i] ? RGB(255, 255, 255) : kInk);
            DrawTextW(dc, schemeNames[i], -1, &schemePills[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        SelectObject(dc, smallFont);
        SetTextColor(dc, kInk);
        RECT autoName{autoRow.left, autoRow.top, autoRow.right - S(74), autoRow.bottom};
        DrawTextW(dc, L"四码上屏", -1, &autoName, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawSwitch(dc, SwitchBox(autoRow), g_wubiAuto);
        const wchar_t *heads[] = {L"输入", L"候选"};
        const wchar_t *names[] = {L"中文标点", L"全角", L"词语联想", L"自学习", L"英文候选", L"自定义短语", L"模糊音", L"自动纠错"};
        const wchar_t *notes[] = {L"逗号句号用中文", L"字母数字用全角", L"选完接着提示下一个", L"记住你选过的词", L"英文单词出现在候选里", L"自己的缩写可以直接出", L"平卷舌、前后鼻音可混打", L"写完一句顺手改语病"};
        const bool on[] = {g_cnPunct, g_fullWidth, g_optPredict, g_optLearn, g_optMix, g_optCustom, g_optFuzzy, g_optFix};
        for (int column = 0; column < 2; ++column) {
            RECT card = InputCard(column);
            WhiteCard(dc, card);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            RECT heading{card.left + S(22), card.top + S(8), card.right - S(16), card.top + S(58)};
            DrawTextW(dc, heads[column], -1, &heading, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        for (int i = 0; i < 8; ++i) {
            RECT row = InputRow(i);
            hoverRow(HitInput, i, row);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            const int mid = (row.top + row.bottom) / 2;
            RECT title{row.left + S(16), row.top + S(4), row.right - S(92), mid + S(2)};
            DrawTextW(dc, names[i], -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(dc, smallFont);
            SetTextColor(dc, kMuted);
            RECT note{row.left + S(16), mid - S(2), row.right - S(92), row.bottom - S(6)};
            DrawTextW(dc, notes[i], -1, &note, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            DrawSwitch(dc, SwitchBox(row), on[i]);
        }
    } else if (g_setPage == 1) {
        LoadHotkeys();
        RECT card[4]{};
        RECT row[12]{};
        KeyLayout(card, row);
        const wchar_t *titles[] = {L"中英文", L"翻页", L"输入状态", L"选词"};
        for (int i = 0; i < 4; ++i) {
            WhiteCard(dc, card[i]);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            RECT heading{card[i].left + S(22), card[i].top + S(6), card[i].right - S(16), card[i].top + S(52)};
            DrawTextW(dc, titles[i], -1, &heading, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        for (int i = 0; i < 12; ++i) {
            const SetItem &item = kItems[i + 4];
            hoverRow(HitHot, i, row[i]);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            const int mid = (row[i].top + row[i].bottom) / 2;
            RECT name{row[i].left + S(16), row[i].top + S(2), SwitchBox(row[i]).left - S(10), mid + S(2)};
            DrawTextW(dc, item.name, -1, &name, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(dc, smallFont);
            SetTextColor(dc, kMuted);
            RECT hint{row[i].left + S(16), mid - S(2), SwitchBox(row[i]).left - S(10), row[i].bottom - S(4)};
            if (item.hint && item.hint[0]) DrawTextW(dc, item.hint, -1, &hint, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            DrawSwitch(dc, SwitchBox(row[i]), item.flag && *item.flag);
        }
    } else if (g_setPage == 2) {
        LoadUserPhrases();
        ClampPhraseScroll();
        const int total = PhraseTotal();
        for (int i = 0; i < total; ++i) {
            RECT chip = PhraseChip(i);
            if (!ChipVisible(chip)) continue;
            const bool add = i == total - 1;
            const bool hover = g_setHoverKind == HitPhrase && g_setHoverIndex == i;
            FillRound(dc, chip, S(20), hover ? kAccentSoft : kCard);
            HPEN edge = CreatePen(PS_SOLID, hover ? 2 : 1, add || hover ? kAccent : RGB(236, 228, 218));
            HGDIOBJ old = SelectObject(dc, edge);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, chip.left, chip.top, chip.right, chip.bottom, S(20), S(20));
            SelectObject(dc, old);
            DeleteObject(edge);
            SelectObject(dc, nameFont);
            SetTextColor(dc, add ? kAccent : kInk);
            const wchar_t *label = L"＋ 添加";
            std::wstring owned;
            if (!add && i < kSpokenCount) label = kSpoken[i];
            else if (!add) {
                const int at = i - kSpokenCount;
                owned = g_userPhrases[at];
                if (at < static_cast<int>(g_userCodes.size()) && !g_userCodes[at].empty()) owned = g_userCodes[at] + L"  " + owned;
                label = owned.c_str();
            }
            DrawTextW(dc, label, -1, &chip, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else if (g_setPage == 3) {
        RECT card = ClipCard();
        WhiteCard(dc, card);
        if (!g_clipItems.empty()) {
            RECT clear = ClipClearBox();
            const bool clearHover = g_setHoverKind == HitClipClear;
            SetTextColor(dc, clearHover ? kAccent : kMuted);
            DrawTextW(dc, L"清空", -1, &clear, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        if (g_clipItems.empty()) {
            SelectObject(dc, nameFont);
            SetTextColor(dc, kMuted);
            DrawTextW(dc, L"复制文字后会出现在这里", -1, &card, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        const int count = static_cast<int>(g_clipItems.size() < 8 ? g_clipItems.size() : 8);
        for (int i = 0; i < count; ++i) {
            RECT row = ClipRow(i);
            hoverRow(HitClip, i, row);
            SelectObject(dc, smallFont);
            SetTextColor(dc, kMuted);
            RECT number{row.left + S(16), row.top, row.left + S(52), row.bottom};
            std::wstring index = std::to_wstring(i + 1);
            DrawTextW(dc, index.c_str(), -1, &number, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            std::wstring preview;
            for (wchar_t ch : g_clipItems[i]) preview.push_back(ch == L'\n' ? L' ' : ch);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            RECT label{row.left + S(56), row.top, row.right - S(16), row.bottom};
            DrawTextW(dc, preview.c_str(), -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    } else {
        LoadBarConfig();
        RECT card = BarCard();
        WhiteCard(dc, card);
        RECT toggle{card.left + S(12), card.top + S(10), card.right - S(12), card.top + S(78)};
        hoverRow(HitBar, 0, toggle);
        SelectObject(dc, nameFont);
        SetTextColor(dc, kInk);
        RECT showName{toggle.left + S(18), toggle.top, toggle.right - S(96), toggle.bottom};
        DrawTextW(dc, L"在桌面显示工具栏", -1, &showName, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawSwitch(dc, SwitchBox(toggle), !g_barHidden);
        RECT band{card.left + S(20), card.top + S(92), card.right - S(20), card.bottom - S(18)};
        FillRound(dc, band, S(22), kAccentSoft);
        int slots[8]{};
        const int count = ShownSlots(slots, 8);
        const int pillW = S(28) + count * S(48);
        const int pillH = S(56);
        RECT pill{(band.left + band.right - pillW) / 2, (band.top + band.bottom - pillH) / 2, (band.left + band.right + pillW) / 2, (band.top + band.bottom + pillH) / 2};
        FillRound(dc, pill, S(28), kCard);
        SelectObject(dc, markFont);
        SetTextColor(dc, kInk);
        for (int i = 0; i < count; ++i) {
            RECT cell{pill.left + S(14) + i * S(48), pill.top, pill.left + S(14) + (i + 1) * S(48), pill.bottom};
            DrawTextW(dc, SlotMark(slots[i]), -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        const wchar_t *tileName[] = {L"中英切换", L"标点", L"全半角", L"简繁", L"表情"};
        const wchar_t *tileMark[] = {L"中", L"。", L"半", L"简", L"☺"};
        const bool tileOn[] = {g_showMode, g_showPunct, g_showWidth, g_showScript, g_showEmoji};
        for (int i = 0; i < 5; ++i) {
            RECT tile = TileRect(i);
            WhiteCard(dc, tile);
            if (g_setHoverKind == HitTile && g_setHoverIndex == i) {
                HPEN edge = CreatePen(PS_SOLID, 2, kAccent);
                HGDIOBJ old = SelectObject(dc, edge);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                RoundRect(dc, tile.left, tile.top, tile.right, tile.bottom, S(24), S(24));
                SelectObject(dc, old);
                DeleteObject(edge);
            }
            HBRUSH wash = CreateSolidBrush(kAccentSoft);
            HPEN washPen = CreatePen(PS_SOLID, 1, kAccentSoft);
            HGDIOBJ oldB = SelectObject(dc, wash);
            HGDIOBJ oldP = SelectObject(dc, washPen);
            const int bubble = S(26);
            Ellipse(dc, (tile.left + tile.right) / 2 - bubble, tile.top + S(22), (tile.left + tile.right) / 2 + bubble, tile.top + S(22) + bubble * 2);
            SelectObject(dc, oldB);
            SelectObject(dc, oldP);
            DeleteObject(wash);
            DeleteObject(washPen);
            SelectObject(dc, markFont);
            SetTextColor(dc, kAccent);
            RECT mark{(tile.left + tile.right) / 2 - bubble, tile.top + S(22), (tile.left + tile.right) / 2 + bubble, tile.top + S(22) + bubble * 2};
            DrawTextW(dc, tileMark[i], -1, &mark, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, nameFont);
            SetTextColor(dc, kInk);
            RECT caption{tile.left + S(4), tile.top + S(22) + bubble * 2 + S(6), tile.right - S(4), tile.top + S(22) + bubble * 2 + S(40)};
            DrawTextW(dc, tileName[i], -1, &caption, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            DrawCheck(dc, (tile.left + tile.right) / 2, tile.bottom - S(24), tileOn[i]);
        }
        RECT vertical = VerticalCard();
        WhiteCard(dc, vertical);
        hoverRow(HitVertical, 0, vertical);
        SelectObject(dc, nameFont);
        SetTextColor(dc, kInk);
        const int verticalMid = (vertical.top + vertical.bottom) / 2;
        RECT verticalName{vertical.left + S(28), vertical.top + S(8), vertical.right - S(100), verticalMid + S(4)};
        DrawTextW(dc, L"垂直排列", -1, &verticalName, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, smallFont);
        SetTextColor(dc, kMuted);
        RECT verticalNote{vertical.left + S(28), verticalMid - S(2), vertical.right - S(100), vertical.bottom - S(10)};
        DrawTextW(dc, L"工具栏改成竖着放", -1, &verticalNote, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawSwitch(dc, SwitchBox(vertical), g_vertical);
    }

    SelectObject(dc, oldFont);
    DeleteObject(titleFont);
    DeleteObject(nameFont);
    DeleteObject(smallFont);
    DeleteObject(markFont);
}

int CurrentLanguage() {
    if (g_handler && g_handler->EnglishMode()) return 1;
    if (g_wubi) return 3;
    if (g_handler && g_handler->TraditionalMode()) return 2;
    return 0;
}

LRESULT CALLBACK LangProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_MOUSEMOVE) {
        int row = static_cast<short>(HIWORD(lParam)) / U(52);
        if (row < 0 || row > 3) row = -1;
        if (row != g_langHover) {
            g_langHover = row;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        const int row = static_cast<short>(HIWORD(lParam)) / U(52);
        if (g_handler && row >= 0 && row < 4) g_handler->SetLanguage(row);
        ShowWindow(hwnd, SW_HIDE);
        if (g_toolbar) InvalidateRect(g_toolbar, nullptr, FALSE);
        return 0;
    }
    if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(hwnd, &paint);
    RECT rect{};
    GetClientRect(hwnd, &rect);
    HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &rect, background);
    DeleteObject(background);
    SetBkMode(dc, TRANSPARENT);
    HFONT font = CreateFontW(U(20), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, font);
    const wchar_t *names[] = {L"中文", L"英文", L"繁体", L"五笔"};
    const int current = CurrentLanguage();
    for (int i = 0; i < 4; ++i) {
        const int rowH = U(52);
        RECT row{U(6), U(6) + i * rowH, rect.right - U(6), U(6) + (i + 1) * rowH - U(4)};
        if (i == g_langHover || i == current) {
            HBRUSH wash = CreateSolidBrush(i == current ? RGB(7, 193, 96) : RGB(225, 247, 234));
            FillRect(dc, &row, wash);
            DeleteObject(wash);
        }
        SetTextColor(dc, i == current ? RGB(255, 255, 255) : RGB(23, 48, 36));
        DrawTextW(dc, names[i], -1, &row, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(dc, old);
    DeleteObject(font);
    EndPaint(hwnd, &paint);
    return 0;
}

void ShowLangMenu(HWND bar) {
    static bool ready = false;
    if (!ready) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = LangProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.lpszClassName = L"TRIME.Lang";
        RegisterClassW(&cls);
        ready = true;
    }
    if (!g_lang) {
        g_lang = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Lang", L"", WS_POPUP, 0, 0, U(210), U(8) + 4 * U(52), nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!g_lang) return;
    if (IsWindowVisible(g_lang)) {
        ShowWindow(g_lang, SW_HIDE);
        return;
    }
    int slots[8]{};
    const int count = ShownSlots(slots, 8);
    int index = 0;
    for (int i = 0; i < count; ++i) if (slots[i] == 1) index = i;
    RECT tool{};
    GetWindowRect(bar, &tool);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int menuW = U(210);
    const int menuH = U(8) + 4 * U(52);
    int x = g_vertical ? tool.left - menuW - U(8) : tool.left + UiGrip() + index * UiIcon() - U(16);
    int y = g_vertical ? tool.top + UiGrip() + index * UiIcon() - U(16) : tool.top - menuH - U(8);
    if (y < work.top + 4) y = tool.bottom + 8;
    if (x + menuW > work.right) x = work.right - menuW - 8;
    if (x < work.left) x = work.left + 8;
    g_langHover = CurrentLanguage();
    SetWindowPos(g_lang, HWND_TOPMOST, x, y, menuW, menuH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowRgn(g_lang, CreateRoundRectRgn(0, 0, menuW + 1, menuH + 1, U(16), U(16)), TRUE);
    InvalidateRect(g_lang, nullptr, TRUE);
}

void EnsureClasses() {
    if (g_ready) return;
    WNDCLASSEXW candidate{};
    candidate.cbSize = sizeof(candidate);
    candidate.style = CS_DROPSHADOW;
    candidate.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_MOUSELEAVE) {
            g_candTrack = false;
            g_hover = -1;
            g_toolHover = 0;
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {
            POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            int tool = 0;
            if (PtInRect(&g_prevRect, point)) tool = 1;
            else if (PtInRect(&g_nextRect, point)) tool = 2;
            else if (PtInRect(&g_punctRect, point)) tool = 3;
            else if (PtInRect(&g_emojiRect, point)) tool = 4;
            int hit = -1;
            if (!tool) {
                for (int i = 0; i < static_cast<int>(g_itemRects.size()); ++i) {
                    if (PtInRect(&g_itemRects[i], point)) hit = i;
                }
            }
            if (msg == WM_MOUSEMOVE) {
                if (!g_candTrack) {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&track);
                    g_candTrack = true;
                }
                if (hit != g_hover || tool != g_toolHover) {
                    g_hover = hit;
                    g_toolHover = tool;
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            }
            if (msg == WM_LBUTTONUP && tool) {
                if (tool == 1 && g_handler) g_handler->MoveCandidates(-1);
                else if (tool == 2 && g_handler) g_handler->MoveCandidates(1);
                else if (tool == 3 && g_symbols) {
                    if (IsWindowVisible(g_symbols)) ShowWindow(g_symbols, SW_HIDE);
                    else PlaceByCandidate(g_symbols, 8 * 52, 4 * 52 + 8);
                } else if (tool == 4 && g_emoji) {
                    if (IsWindowVisible(g_emoji)) ShowWindow(g_emoji, SW_HIDE);
                    else PlaceByCandidate(g_emoji, EmojiW(), EmojiH());
                }
                return 0;
            }
            if (msg == WM_LBUTTONUP && g_handler && hit >= 0) g_handler->SelectCandidate(hit);
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HPEN border = CreatePen(PS_SOLID, 2, RGB(210, 210, 210));
        HGDIOBJ oldPen = SelectObject(dc, border);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 1, 1, rect.right - 2, rect.bottom - 2, 18, 18);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        SetBkMode(dc, TRANSPARENT);
        HFONT font = CreateFontW(g_fontSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HFONT emojiFace = CreateFontW(26, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI Emoji");
        HGDIOBJ oldFont = SelectObject(dc, font);
        g_itemRects.clear();
        int x = 10;
        const int selected = g_hover >= 0 && g_hover < static_cast<int>(g_items.size()) ? g_hover : 0;
        const bool grid = g_items.size() > 9;
        if (grid) {
            const int cols = 9;
            const int rowH = g_fontSize + 22;
            const int colW = (rect.right - 16 - 88) / cols;
            for (int i = 0; i < static_cast<int>(g_items.size()); ++i) {
                const int col = i % cols;
                const int row = i / cols;
                RECT chip{8 + col * colW, 6 + row * rowH, 8 + (col + 1) * colW - 4, 6 + (row + 1) * rowH - 4};
                const bool emojiWord = g_items[i].find(L'\xD800') != std::wstring::npos || g_items[i].find(L'\x2764') != std::wstring::npos;
                SelectObject(dc, emojiWord ? emojiFace : font);
                std::wstring number = std::to_wstring(i + 1);
                if (i == selected) {
                    HBRUSH pill = CreateSolidBrush(kAccent);
                    HPEN pillPen = CreatePen(PS_SOLID, 1, kAccent);
                    HGDIOBJ oldBrush = SelectObject(dc, pill);
                    HGDIOBJ oldPill = SelectObject(dc, pillPen);
                    RoundRect(dc, chip.left, chip.top, chip.right, chip.bottom, 12, 12);
                    SelectObject(dc, oldBrush);
                    SelectObject(dc, oldPill);
                    DeleteObject(pill);
                    DeleteObject(pillPen);
                    SetTextColor(dc, RGB(255, 255, 255));
                } else {
                    SetTextColor(dc, RGB(150, 150, 150));
                }
                RECT numberRect{chip.left + 6, chip.top, chip.left + 28, chip.bottom};
                RECT wordRect{chip.left + 28, chip.top, chip.right - 4, chip.bottom};
                DrawTextW(dc, number.c_str(), -1, &numberRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                if (i != selected) SetTextColor(dc, RGB(30, 30, 30));
                DrawTextW(dc, g_items[i].c_str(), -1, &wordRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                g_itemRects.push_back(chip);
            }
            x = rect.right - 84;
        }
        for (int i = grid ? static_cast<int>(g_items.size()) : 0; i < static_cast<int>(g_items.size()); ++i) {
            const bool emojiWord = g_items[i].find(L'\xD800') != std::wstring::npos || g_items[i].find(L'\x2764') != std::wstring::npos;
            SelectObject(dc, emojiWord ? emojiFace : font);
            std::wstring number = std::to_wstring(i + 1);
            SIZE numberSize{};
            SIZE wordSize{};
            GetTextExtentPoint32W(dc, number.c_str(), static_cast<int>(number.size()), &numberSize);
            GetTextExtentPoint32W(dc, g_items[i].c_str(), static_cast<int>(g_items[i].size()), &wordSize);
            const int gap = 4;
            const int padX = 10;
            RECT chip{x, 5, x + padX + numberSize.cx + gap + wordSize.cx + padX, rect.bottom - 5};
            RECT textRect{chip.left + padX, chip.top, chip.right - padX, chip.bottom};
            RECT numberRect{textRect.left, textRect.top, textRect.left + numberSize.cx, textRect.bottom};
            RECT wordRect{numberRect.right + gap, textRect.top, numberRect.right + gap + wordSize.cx, textRect.bottom};
            if (i == selected) {
                HBRUSH pill = CreateSolidBrush(kAccent);
                HPEN pillPen = CreatePen(PS_SOLID, 1, kAccent);
                HGDIOBJ oldBrush = SelectObject(dc, pill);
                HGDIOBJ oldPill = SelectObject(dc, pillPen);
                RoundRect(dc, chip.left, chip.top, chip.right, chip.bottom, 14, 14);
                SelectObject(dc, oldBrush);
                SelectObject(dc, oldPill);
                DeleteObject(pill);
                DeleteObject(pillPen);
                SetTextColor(dc, RGB(255, 255, 255));
            } else {
                SetTextColor(dc, RGB(168, 168, 168));
            }
            DrawTextW(dc, number.c_str(), -1, &numberRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (i != selected) SetTextColor(dc, RGB(30, 30, 30));
            if (emojiWord) DrawColorText(dc, wordRect, g_items[i].c_str(), static_cast<float>(g_fontSize));
            else DrawTextW(dc, g_items[i].c_str(), -1, &wordRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            g_itemRects.push_back(chip);
            x = chip.right + 8;
        }
        x += 8;
        const int btn = 28;
        auto chevron = [&](const RECT &slot, bool down, bool hot) {
            const int cx = (slot.left + slot.right) / 2;
            const int cy = (slot.top + slot.bottom) / 2;
            HPEN pen = CreatePen(PS_SOLID, 2, hot ? kAccent : RGB(120, 120, 120));
            HGDIOBJ old = SelectObject(dc, pen);
            if (down) {
                MoveToEx(dc, cx - 5, cy - 2, nullptr);
                LineTo(dc, cx, cy + 3);
                LineTo(dc, cx + 5, cy - 2);
            } else {
                MoveToEx(dc, cx - 5, cy + 2, nullptr);
                LineTo(dc, cx, cy - 3);
                LineTo(dc, cx + 5, cy + 2);
            }
            SelectObject(dc, old);
            DeleteObject(pen);
        };
        g_prevRect = RECT{x, 4, x + btn, rect.bottom - 4};
        g_nextRect = RECT{x + btn, 4, x + btn * 2, rect.bottom - 4};
        g_punctRect = RECT{0, 0, 0, 0};
        g_emojiRect = RECT{x + btn * 2 + 4, 4, x + btn * 3 + 4, rect.bottom - 4};
        chevron(g_prevRect, false, g_toolHover == 1);
        chevron(g_nextRect, true, g_toolHover == 2);
        const int gx = (g_emojiRect.left + g_emojiRect.right) / 2;
        const int gy = (g_emojiRect.top + g_emojiRect.bottom) / 2;
        HBRUSH dot = CreateSolidBrush(g_toolHover == 4 ? kAccent : RGB(90, 90, 90));
        HGDIOBJ oldDot = SelectObject(dc, dot);
        SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, gx - 7, gy - 7, gx - 2, gy - 2);
        Ellipse(dc, gx + 2, gy - 7, gx + 7, gy - 2);
        Ellipse(dc, gx - 7, gy + 2, gx - 2, gy + 7);
        Ellipse(dc, gx + 2, gy + 2, gx + 7, gy + 7);
        SelectObject(dc, oldDot);
        DeleteObject(dot);
        SelectObject(dc, oldFont);
        DeleteObject(emojiFace);
        DeleteObject(font);
        EndPaint(hwnd, &paint);
        return 0;
    };
    candidate.hCursor = LoadCursor(nullptr, IDC_ARROW);
    candidate.hInstance = GetModuleHandleW(nullptr);
    candidate.lpszClassName = kCandidateClass;
    RegisterClassExW(&candidate);

    WNDCLASSEXW tool{};
    tool.cbSize = sizeof(tool);
    tool.style = CS_DROPSHADOW;
    tool.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_CLIPBOARDUPDATE) {
            CaptureClipboard();
            return 0;
        }
        if (msg == WM_TIMER) {
            RefreshBar();
            return 0;
        }
        if (msg == WM_SETCURSOR) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(hwnd, &pt);
            if ((g_vertical ? pt.y < UiGrip() : pt.x < UiGrip()) || g_dragging) {
                SetCursor(LoadCursor(nullptr, IDC_SIZEALL));
                return TRUE;
            }
        }
        if (msg == WM_LBUTTONDOWN) {
            SetCapture(hwnd);
            g_dragging = true;
            g_dragMoved = false;
            GetCursorPos(&g_dragCursor);
            RECT rc;
            GetWindowRect(hwnd, &rc);
            g_dragOrigin = {rc.left, rc.top};
            return 0;
        }
        if (msg == WM_MOUSELEAVE) {
            g_trackLeave = false;
            g_hoverSlot = -1;
            HideTip();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_MOUSEMOVE && !g_dragging) {
            if (!g_trackLeave) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                g_trackLeave = true;
            }
            RememberHover(hwnd, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
            return 0;
        }
        if (msg == WM_MOUSEMOVE && g_dragging) {
            POINT now;
            GetCursorPos(&now);
            int dx = now.x - g_dragCursor.x;
            int dy = now.y - g_dragCursor.y;
            if (dx * dx + dy * dy > 16) g_dragMoved = true;
            if (g_dragMoved) {
                g_toolX = g_dragOrigin.x + dx;
                g_toolY = g_dragOrigin.y + dy;
                RECT work{};
                SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
                RECT current{};
                GetWindowRect(hwnd, &current);
                const int barW = (current.right - current.left) > 20 ? current.right - current.left : UiToolSpan();
                const int barH = (current.bottom - current.top) > 20 ? current.bottom - current.top : UiToolH();
                if (g_toolX < work.left) g_toolX = work.left;
                if (g_toolY < work.top) g_toolY = work.top;
                if (g_toolX > work.right - barW) g_toolX = work.right - barW;
                if (g_toolY > work.bottom - barH) g_toolY = work.bottom - barH;
                SetWindowPos(hwnd, HWND_TOPMOST, g_toolX, g_toolY, barW, barH, SWP_NOACTIVATE | SWP_NOSIZE);
            }
            return 0;
        }
        if (msg == WM_RBUTTONUP) {
            HideTip();
            return 0;
        }
        if (msg == WM_LBUTTONUP) {
            bool moved = g_dragMoved;
            g_dragging = false;
            g_dragMoved = false;
            ReleaseCapture();
            if (moved) {
                wchar_t appdata[MAX_PATH]{};
                if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) {
                    std::wstring dir = std::wstring(appdata) + L"\\TRIME";
                    CreateDirectoryW(dir.c_str(), nullptr);
                    FILE *file = nullptr;
                    if (_wfopen_s(&file, (dir + L"\\toolbar.pos").c_str(), L"w") == 0 && file) {
                        fwprintf(file, L"%d %d\n", g_toolX, g_toolY);
                        fclose(file);
                    }
                }
                return 0;
            }
            int clickX = static_cast<short>(LOWORD(lParam));
            int clickY = static_cast<short>(HIWORD(lParam));
            HideTip();
            const int slot = HitSlot(clickX, clickY);
            if (g_barHidden || slot == 9) {
                g_barHidden = false;
                SaveBarHidden();
                RefreshBar();
                return 0;
            }
            if (g_handler && slot == 1) ShowLangMenu(hwnd);
            if (g_handler && slot == 2) g_handler->ToggleGrammarGroup("cnPunct");
            if (g_handler && slot == 3) g_handler->ToggleGrammarGroup("fullWidth");
            if (g_handler && slot == 4) g_handler->ToggleScript();
            if (g_handler && slot == 7) g_handler->ShowSettingsMenu();
            if (slot == 6 && g_emoji) {
                if (IsWindowVisible(g_emoji)) ShowWindow(g_emoji, SW_HIDE);
                else {
                    RECT tool{};
                    GetWindowRect(hwnd, &tool);
                    int panelW = EmojiW();
                    int panelH = EmojiH();
                    RECT work{};
                    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
                    int ex = tool.left;
                    int ey = tool.top - panelH - 10;
                    if (ey < work.top) ey = tool.bottom + 10;
                    if (ex + panelW > work.right) ex = work.right - panelW;
                    SetWindowPos(g_emoji, HWND_TOPMOST, ex, ey, panelW, panelH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
                    InvalidateRect(g_emoji, nullptr, TRUE);
                }
            }
            InvalidateRect(hwnd, nullptr, TRUE);
            if (g_hoverSlot >= 0) ShowTip(hwnd, g_hoverSlot);
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        const int edge = (rect.bottom - rect.top) / 2;
        HPEN border = CreatePen(PS_SOLID, 1, RGB(210, 210, 210));
        HGDIOBJ oldPen = SelectObject(dc, border);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 0, 0, rect.right - 1, rect.bottom - 1, edge, edge);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        if (g_barHidden) {
            SetBkMode(dc, TRANSPARENT);
            const int chipPx = (rect.bottom - rect.top) * 42 / 100;
            HFONT chipFont = CreateFontW(chipPx < 12 ? 12 : chipPx, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ oldChip = SelectObject(dc, chipFont);
            SetTextColor(dc, kAccent);
            DrawTextW(dc, L"TR", -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, oldChip);
            DeleteObject(chipFont);
            EndPaint(hwnd, &paint);
            return 0;
        }
        DrawBarFace(dc, rect);
        EndPaint(hwnd, &paint);
        return 0;
    };
    tool.hCursor = LoadCursor(nullptr, IDC_ARROW);
    tool.hInstance = GetModuleHandleW(nullptr);
    tool.lpszClassName = kToolClass;
    RegisterClassExW(&tool);

    WNDCLASSEXW emojiClass{};
    emojiClass.cbSize = sizeof(emojiClass);
    emojiClass.style = CS_DROPSHADOW;
    emojiClass.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_LBUTTONDOWN) {
            SetCapture(hwnd);
            return 0;
        }
        if (msg == WM_LBUTTONUP) {
            ReleaseCapture();
            int x = static_cast<short>(LOWORD(lParam));
            int y = static_cast<short>(HIWORD(lParam));
            const bool symbolTab = g_emojiTab == kEmojiTabCount - 1;
            if (y >= kEmojiRows * EmojiCell()) {
                int tab = x / (EmojiW() / kEmojiTabCount);
                if (tab >= 0 && tab < kEmojiTabCount) {
                    g_emojiTab = tab;
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
                return 0;
            }
            int column = x / EmojiCell();
            int row = y / EmojiCell();
            int index = row * kEmojiCols + column;
            if (g_handler && symbolTab && index >= 0 && index < kSymbolPages[0].count) g_handler->CommitText(kSymbolPages[0].items[index]);
            else if (g_handler && !symbolTab && g_emojiTab >= 0 && g_emojiTab < kEmojiTabCount - 1 && index >= 0 && index < kEmojiCounts[g_emojiTab]) {
                g_handler->CommitText(kEmojiPages[g_emojiTab][index]);
            }
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HPEN edge = CreatePen(PS_SOLID, 1, RGB(220, 220, 220));
        HGDIOBJ oldEdge = SelectObject(dc, edge);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 1, 1, rect.right - 1, rect.bottom - 1, 16, 16);
        SelectObject(dc, oldEdge);
        DeleteObject(edge);
        RECT tabs{0, kEmojiRows * EmojiCell(), rect.right, rect.bottom};
        HBRUSH tabFill = CreateSolidBrush(RGB(245, 245, 247));
        FillRect(dc, &tabs, tabFill);
        DeleteObject(tabFill);
        const bool symbolTab = g_emojiTab == kEmojiTabCount - 1;
        if (symbolTab) {
            HFONT face = CreateFontW(28, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, face);
            for (int i = 0; i < kSymbolPages[0].count && i < kEmojiCols * kEmojiRows; ++i) {
                RECT cell{(i % kEmojiCols) * EmojiCell() + 4, (i / kEmojiCols) * EmojiCell() + 4, (i % kEmojiCols) * EmojiCell() + EmojiCell() - 4, (i / kEmojiCols) * EmojiCell() + EmojiCell() - 4};
                DrawTextW(dc, kSymbolPages[0].items[i], -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            SelectObject(dc, old);
            DeleteObject(face);
        } else {
            const int shown = kEmojiCounts[g_emojiTab];
            for (int i = 0; i < shown && i < kEmojiCols * kEmojiRows; ++i) {
                RECT cell{(i % kEmojiCols) * EmojiCell() + 4, (i / kEmojiCols) * EmojiCell() + 4, (i % kEmojiCols) * EmojiCell() + EmojiCell() - 4, (i / kEmojiCols) * EmojiCell() + EmojiCell() - 4};
                DrawColorText(dc, cell, kEmojiPages[g_emojiTab][i], 34);
            }
        }
        const int tabW = EmojiW() / kEmojiTabCount;
        for (int i = 0; i < kEmojiTabCount; ++i) {
            RECT cell{i * tabW, kEmojiRows * EmojiCell(), (i + 1) * tabW, rect.bottom};
            if (i == g_emojiTab) {
                HBRUSH mark = CreateSolidBrush(kAccentSoft);
                FillRect(dc, &cell, mark);
                DeleteObject(mark);
            }
            DrawColorText(dc, cell, kEmojiTabs[i], static_cast<float>(U(26)));
        }
        EndPaint(hwnd, &paint);
        return 0;
    };
    emojiClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    emojiClass.hInstance = GetModuleHandleW(nullptr);
    emojiClass.lpszClassName = L"TRIME.Emoji";
    RegisterClassExW(&emojiClass);

    WNDCLASSEXW symbolClass{};
    symbolClass.cbSize = sizeof(symbolClass);
    symbolClass.style = CS_DROPSHADOW;
    symbolClass.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_LBUTTONDOWN) {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            RECT closer = SymbolCloseBox(hwnd);
            if (!PtInRect(&closer, POINT{x, y}) && y < SymbolTabH()) {
                g_symbolDrag = true;
                g_symbolDragMoved = false;
                GetCursorPos(&g_symbolDragPt);
                RECT box{};
                GetWindowRect(hwnd, &box);
                g_symbolDragWin = POINT{box.left, box.top};
                SetCapture(hwnd);
            }
            return 0;
        }
        if (msg == WM_MOUSEMOVE) {
            if (g_symbolDrag && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                POINT now{};
                GetCursorPos(&now);
                const int dx = now.x - g_symbolDragPt.x;
                const int dy = now.y - g_symbolDragPt.y;
                if (abs(dx) > 3 || abs(dy) > 3) g_symbolDragMoved = true;
                if (g_symbolDragMoved) SetWindowPos(hwnd, HWND_TOPMOST, g_symbolDragWin.x + dx, g_symbolDragWin.y + dy, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                return 0;
            }
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            int hover = -1;
            if (y >= SymbolTabH()) {
                const int column = (x - Sym(12)) / SymbolCell();
                const int row = (y - SymbolTabH() - Sym(8)) / SymbolCell();
                if (column >= 0 && column < kSymbolCols && row >= 0) hover = row * kSymbolCols + column;
                if (hover >= kSymbolPages[g_symbolTab].count) hover = -1;
            }
            if (hover != g_symbolHover) {
                g_symbolHover = hover;
                if (hover >= 0) g_symbolPick = hover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (msg == WM_MOUSEWHEEL) {
            UiSymbolShift(static_cast<short>(HIWORD(wParam)) > 0 ? -1 : 1);
            return 0;
        }
        if (msg == WM_TIMER && wParam == 3) {
            if (g_symbolDrag) return 0;
            if ((GetAsyncKeyState(VK_LBUTTON) & 0x8000) == 0) return 0;
            POINT pt{};
            if (!GetCursorPos(&pt)) return 0;
            RECT box{};
            GetWindowRect(hwnd, &box);
            if (!PtInRect(&box, pt)) UiSymbolClose();
            return 0;
        }
        if (msg == WM_LBUTTONUP) {
            if (g_symbolDrag) {
                g_symbolDrag = false;
                ReleaseCapture();
                if (g_symbolDragMoved) {
                    RECT box{};
                    GetWindowRect(hwnd, &box);
                    g_symbolX = box.left;
                    g_symbolY = box.top;
                    g_symbolPosKnown = true;
                    wchar_t appdata[MAX_PATH]{};
                    if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) {
                        std::wstring dir = std::wstring(appdata) + L"\\TRIME";
                        CreateDirectoryW(dir.c_str(), nullptr);
                        FILE *file = nullptr;
                        if (_wfopen_s(&file, (dir + L"\\symbol.pos").c_str(), L"w") == 0 && file) {
                            fwprintf(file, L"%d %d\n", g_symbolX, g_symbolY);
                            fclose(file);
                        }
                    }
                    return 0;
                }
            }
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            RECT closer = SymbolCloseBox(hwnd);
            if (PtInRect(&closer, POINT{x, y})) {
                UiSymbolClose();
                return 0;
            }
            RECT client{};
            GetClientRect(hwnd, &client);
            if (y < SymbolTabH()) {
                const int tabRight = client.right - Sym(40);
                const int tabW = tabRight > 0 ? tabRight / kSymbolPageCount : 1;
                const int tab = tabW > 0 ? x / tabW : 0;
                if (tab >= 0 && tab < kSymbolPageCount && tab != g_symbolTab) {
                    g_symbolTab = tab;
                    g_symbolHover = -1;
                    g_symbolPick = 0;
                    UiShowSymbols();
                }
                return 0;
            }
            const int column = (x - Sym(12)) / SymbolCell();
            const int row = (y - SymbolTabH() - Sym(8)) / SymbolCell();
            const int index = row * kSymbolCols + column;
            if (column >= 0 && column < kSymbolCols && row >= 0) UiSymbolPick(index);
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC windowDc = BeginPaint(hwnd, &paint);
        RECT rect{};
        GetClientRect(hwnd, &rect);
        HDC dc = CreateCompatibleDC(windowDc);
        HBITMAP buffer = CreateCompatibleBitmap(windowDc, rect.right > 0 ? rect.right : 1, rect.bottom > 0 ? rect.bottom : 1);
        HGDIOBJ oldBuffer = SelectObject(dc, buffer);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        SetBkMode(dc, TRANSPARENT);
        RECT tabs{0, 0, rect.right, SymbolTabH()};
        HBRUSH tabFill = CreateSolidBrush(RGB(244, 248, 245));
        FillRect(dc, &tabs, tabFill);
        DeleteObject(tabFill);
        HFONT tabFont = CreateFontW(Sym(22), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HFONT face = CreateFontW(-Sym(22), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HFONT numFont = CreateFontW(Sym(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        const int tabRight = rect.right - Sym(40);
        const int tabW = tabRight > 0 ? tabRight / kSymbolPageCount : 1;
        HGDIOBJ old = SelectObject(dc, tabFont);
        for (int i = 0; i < kSymbolPageCount; ++i) {
            RECT tab{i * tabW, 0, (i + 1) * tabW, SymbolTabH()};
            if (i == g_symbolTab) {
                HBRUSH on = CreateSolidBrush(RGB(225, 247, 234));
                FillRect(dc, &tab, on);
                DeleteObject(on);
                SetTextColor(dc, kAccent);
            } else SetTextColor(dc, RGB(70, 90, 80));
            DrawTextW(dc, kSymbolPages[i].name, -1, &tab, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        RECT closer = SymbolCloseBox(hwnd);
        HPEN cross = CreatePen(PS_SOLID, 2, RGB(90, 110, 98));
        HGDIOBJ oldCross = SelectObject(dc, cross);
        const int ccx = (closer.left + closer.right) / 2;
        const int ccy = (closer.top + closer.bottom) / 2;
        const int arm = Sym(5);
        MoveToEx(dc, ccx - arm, ccy - arm, nullptr);
        LineTo(dc, ccx + arm, ccy + arm);
        MoveToEx(dc, ccx + arm, ccy - arm, nullptr);
        LineTo(dc, ccx - arm, ccy + arm);
        SelectObject(dc, oldCross);
        DeleteObject(cross);
        const SymbolPage &page = kSymbolPages[g_symbolTab];
        SelectObject(dc, face);
        SetTextColor(dc, kInk);
        const int shown = page.count < kSymbolCols * 5 ? page.count : kSymbolCols * 5;
        for (int i = 0; i < shown; ++i) {
            const int column = i % kSymbolCols;
            const int row = i / kSymbolCols;
            RECT cell{Sym(12) + column * SymbolCell(), SymbolTabH() + Sym(8) + row * SymbolCell(), Sym(12) + (column + 1) * SymbolCell(), SymbolTabH() + Sym(8) + (row + 1) * SymbolCell()};
            if (i == g_symbolHover || i == g_symbolPick) {
                HBRUSH wash = CreateSolidBrush(i == g_symbolPick ? RGB(7, 193, 96) : RGB(225, 247, 234));
                FillRect(dc, &cell, wash);
                DeleteObject(wash);
                if (i == g_symbolPick) SetTextColor(dc, RGB(255, 255, 255));
            }
            DrawTextW(dc, page.items[i], -1, &cell, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            if (i < 9) {
                wchar_t mark[2] = {static_cast<wchar_t>(L'1' + i), 0};
                RECT number{cell.left + Sym(4), cell.top + Sym(2), cell.left + Sym(22), cell.top + Sym(20)};
                SelectObject(dc, numFont);
                SetTextColor(dc, i == g_symbolPick ? RGB(255, 255, 255) : kAccent);
                DrawTextW(dc, mark, -1, &number, DT_LEFT | DT_TOP | DT_SINGLELINE);
                SelectObject(dc, face);
                SetTextColor(dc, i == g_symbolPick ? RGB(255, 255, 255) : kInk);
            }
            if (i != g_symbolPick) SetTextColor(dc, kInk);
        }
        SelectObject(dc, numFont);
        SetTextColor(dc, RGB(120, 140, 130));
        RECT hint{Sym(12), rect.bottom - Sym(32), rect.right - Sym(12), rect.bottom - Sym(6)};
        DrawTextW(dc, L"方向键移动    1-9 选择    - = 换一类    滚轮也可换    Esc 关闭", -1, &hint, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(dc, old);
        DeleteObject(tabFont);
        DeleteObject(face);
        DeleteObject(numFont);
        BitBlt(windowDc, 0, 0, rect.right, rect.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, oldBuffer);
        DeleteObject(buffer);
        DeleteDC(dc);
        EndPaint(hwnd, &paint);
        return 0;
    };
    symbolClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    symbolClass.hInstance = GetModuleHandleW(nullptr);
    symbolClass.lpszClassName = L"TRIME.Symbols";
    RegisterClassExW(&symbolClass);

    WNDCLASSEXW settings{};
    settings.cbSize = sizeof(settings);
    settings.style = CS_DROPSHADOW;
    settings.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_ERASEBKGND) return 1;
        if (msg == WM_SHOWWINDOW && wParam) {
            LoadHotkeys();
            LoadBarConfig();
            if (g_setPage == 2) LoadUserPhrases();
            if (g_setPage == 3) {
                LoadClipItems();
                CaptureClipboard();
            }
        }
        if (msg == WM_MOUSEWHEEL && g_setPage == 2) {
            g_phraseScroll -= GET_WHEEL_DELTA_WPARAM(wParam) / 2;
            ClampPhraseScroll();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (msg == WM_LBUTTONDBLCLK && g_setPage == 0 && g_handler) {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            RECT font = FontCard();
            RECT sizeBox{font.right - S(84), font.top, font.right - S(24), font.bottom};
            if (PtInRect(&sizeBox, POINT{x, y})) g_handler->ToggleGrammarGroup("size=0");
            return 0;
        }
        if (msg == WM_RBUTTONUP) {
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            const SetHit hit = HitSettings(x, y);
            if (hit.kind == HitPhrase) {
                const int at = hit.index - kSpokenCount;
                if (at >= 0 && at < static_cast<int>(g_userPhrases.size())) DeleteUserPhrase(at);
            } else if (hit.kind == HitClip && hit.index >= 0 && hit.index < static_cast<int>(g_clipItems.size())) {
                g_clipItems.erase(g_clipItems.begin() + hit.index);
                SaveClipItems();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        auto slideFont = [&](int x) {
            RECT font = FontCard();
            int left = 0;
            int right = 0;
            int trackY = 0;
            FontTrack(font, left, right, trackY);
            if (x < left) x = left;
            if (x > right) x = right;
            int size = 12 + (x - left) * 20 / (right - left);
            if (size < 12) size = 12;
            if (size > 32) size = 32;
            g_fontAuto = false;
            if (g_handler && size != g_fontSize) g_handler->ToggleGrammarGroup(std::string("size=") + std::to_string(size));
        };
        if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_MOUSELEAVE) {
            if (msg == WM_MOUSELEAVE) {
                g_setTrack = false;
                g_sliding = false;
                g_setHoverKind = HitNone;
                g_setHoverIndex = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const int x = static_cast<short>(LOWORD(lParam));
            const int y = static_cast<short>(HIWORD(lParam));
            if (!g_setTrack) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
                g_setTrack = true;
            }
            if (g_sliding && g_setPage == 0 && (msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP)) slideFont(x);
            if (msg == WM_LBUTTONDOWN) {
                const SetHit hit = HitSettings(x, y);
                if (hit.kind == HitSlide) {
                    g_sliding = true;
                    SetCapture(hwnd);
                    slideFont(x);
                }
                return 0;
            }
            if (msg == WM_LBUTTONUP) {
                const bool sliding = g_sliding;
                g_sliding = false;
                ReleaseCapture();
                if (!sliding) ApplySettings(hwnd, HitSettings(x, y));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            const SetHit hit = HitSettings(x, y);
            if (hit.kind != g_setHoverKind || hit.index != g_setHoverIndex) {
                g_setHoverKind = hit.kind;
                g_setHoverIndex = hit.index;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HDC memory = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, rect.right, rect.bottom);
        HGDIOBJ oldBitmap = SelectObject(memory, bitmap);
        PaintSettings(memory, rect);
        BitBlt(dc, 0, 0, rect.right, rect.bottom, memory, 0, 0, SRCCOPY);
        SelectObject(memory, oldBitmap);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(hwnd, &paint);
        return 0;
    };
    settings.hCursor = LoadCursor(nullptr, IDC_ARROW);
    settings.hInstance = GetModuleHandleW(nullptr);
    settings.lpszClassName = L"TRIME.Settings";
    RegisterClassExW(&settings);

    WNDCLASSEXW tip{};
    tip.cbSize = sizeof(tip);
    tip.style = CS_DROPSHADOW;
    tip.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HPEN edge = CreatePen(PS_SOLID, 1, RGB(210, 210, 210));
        HGDIOBJ oldPen = SelectObject(dc, edge);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 0, 0, rect.right - 1, rect.bottom - 1, 12, 12);
        SelectObject(dc, oldPen);
        DeleteObject(edge);
        SetBkMode(dc, TRANSPARENT);
        HFONT font = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HGDIOBJ old = SelectObject(dc, font);
        SetTextColor(dc, RGB(32, 32, 32));
        RECT text{12, 0, rect.right - 8, rect.bottom};
        DrawTextW(dc, g_tipText, -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(dc, old);
        DeleteObject(font);
        EndPaint(hwnd, &paint);
        return 0;
    };
    tip.hCursor = LoadCursor(nullptr, IDC_ARROW);
    tip.hInstance = GetModuleHandleW(nullptr);
    tip.lpszClassName = L"TRIME.Tip";
    RegisterClassExW(&tip);
    if (!g_tip) {
        g_tip = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Tip", L"", WS_POPUP, 0, 0, 40, 36, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    WNDCLASSEXW notice{};
    notice.cbSize = sizeof(notice);
    notice.style = CS_DROPSHADOW;
    notice.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_TIMER) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HBRUSH accent = CreateSolidBrush(kAccent);
        RECT bar{0, 0, 4, rect.bottom};
        FillRect(dc, &bar, accent);
        DeleteObject(accent);
        HPEN edge = CreatePen(PS_SOLID, 1, RGB(226, 226, 228));
        HGDIOBJ oldPen = SelectObject(dc, edge);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 1, 1, rect.right - 1, rect.bottom - 1, 16, 16);
        SelectObject(dc, oldPen);
        DeleteObject(edge);
        SetBkMode(dc, TRANSPARENT);
        HFONT titleFont = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HFONT bodyFont = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HGDIOBJ old = SelectObject(dc, titleFont);
        SetTextColor(dc, kAccent);
        RECT heading{16, 8, rect.right - 12, 30};
        DrawTextW(dc, L"语法", -1, &heading, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, bodyFont);
        SetTextColor(dc, RGB(32, 32, 32));
        wchar_t text[512]{};
        GetWindowTextW(hwnd, text, 512);
        RECT body{16, 32, rect.right - 12, rect.bottom - 8};
        DrawTextW(dc, text, -1, &body, DT_LEFT | DT_WORDBREAK);
        SelectObject(dc, old);
        DeleteObject(titleFont);
        DeleteObject(bodyFont);
        EndPaint(hwnd, &paint);
        return 0;
    };
    notice.hCursor = LoadCursor(nullptr, IDC_ARROW);
    notice.hInstance = GetModuleHandleW(nullptr);
    notice.lpszClassName = L"TRIME.Notice";
    RegisterClassExW(&notice);
    if (!g_notice) {
        g_notice = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Notice", L"", WS_POPUP, 0, 0, 220, 72, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    WNDCLASSEXW clip{};
    clip.cbSize = sizeof(clip);
    clip.style = CS_DROPSHADOW;
    clip.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_MOUSEMOVE) {
            int y = static_cast<short>(HIWORD(lParam));
            int row = y < 44 ? -1 : (y - 44) / 44;
            if (row >= static_cast<int>(g_clipItems.size())) row = -1;
            if (row != g_clipHover) {
                g_clipHover = row;
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        if (msg == WM_LBUTTONUP) {
            int y = static_cast<short>(HIWORD(lParam));
            int row = y < 44 ? -1 : (y - 44) / 44;
            if (g_handler && row >= 0 && row < static_cast<int>(g_clipItems.size())) {
                g_handler->CommitText(g_clipItems[row]);
                ShowWindow(hwnd, SW_HIDE);
            }
            return 0;
        }
        if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HBRUSH accent = CreateSolidBrush(kAccent);
        RECT bar{0, 0, 4, rect.bottom};
        FillRect(dc, &bar, accent);
        DeleteObject(accent);
        HPEN edge = CreatePen(PS_SOLID, 1, RGB(226, 226, 228));
        HGDIOBJ oldPen = SelectObject(dc, edge);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 1, 1, rect.right - 1, rect.bottom - 1, 16, 16);
        SelectObject(dc, oldPen);
        DeleteObject(edge);
        SetBkMode(dc, TRANSPARENT);
        HFONT titleFont = CreateFontW(16, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HFONT font = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HGDIOBJ old = SelectObject(dc, titleFont);
        SetTextColor(dc, RGB(32, 32, 32));
        RECT title{16, 0, rect.right - 12, 44};
        DrawTextW(dc, L"剪贴板", -1, &title, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, font);
        if (g_clipItems.empty()) {
            SetTextColor(dc, RGB(140, 140, 140));
            RECT empty{16, 44, rect.right - 12, rect.bottom};
            DrawTextW(dc, L"复制文字后会出现在这里", -1, &empty, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        }
        for (int i = 0; i < static_cast<int>(g_clipItems.size()) && i < 8; ++i) {
            RECT row{8, 44 + i * 44, rect.right - 8, 44 + (i + 1) * 44};
            if (i == g_clipHover) {
                HBRUSH wash = CreateSolidBrush(RGB(245, 245, 245));
                FillRect(dc, &row, wash);
                DeleteObject(wash);
            }
            std::wstring preview;
            for (wchar_t ch : g_clipItems[i]) preview.push_back(ch == L'\n' ? L' ' : ch);
            SetTextColor(dc, RGB(32, 32, 32));
            RECT label{row.left + 10, row.top, row.right - 8, row.bottom};
            DrawTextW(dc, preview.c_str(), -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        SelectObject(dc, old);
        DeleteObject(titleFont);
        DeleteObject(font);
        EndPaint(hwnd, &paint);
        return 0;
    };
    clip.hCursor = LoadCursor(nullptr, IDC_ARROW);
    clip.hInstance = GetModuleHandleW(nullptr);
    clip.lpszClassName = L"TRIME.Clipboard";
    RegisterClassExW(&clip);
    if (!g_clipWnd) {
        g_clipWnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Clipboard", L"", WS_POPUP, 0, 0, 360, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    g_ready = true;
}

void ShowClipboardPanel() {
    EnsureClasses();
    if (!g_clipWnd) return;
    LoadClipItems();
    g_clipHover = -1;
    const int rows = g_clipItems.empty() ? 1 : static_cast<int>(g_clipItems.size() < 8 ? g_clipItems.size() : 8);
    const int height = 44 + rows * 44 + 8;
    const int width = 360;
    POINT point{};
    GetCursorPos(&point);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = point.x - 24;
    int y = point.y - height - 8;
    if (x + width > work.right - 8) x = work.right - width - 8;
    if (x < work.left + 8) x = work.left + 8;
    if (y < work.top + 8) y = point.y + 12;
    if (y + height > work.bottom - 8) y = work.bottom - height - 8;
    SetWindowPos(g_clipWnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowRgn(g_clipWnd, CreateRoundRectRgn(0, 0, width + 1, height + 1, 16, 16), TRUE);
    InvalidateRect(g_clipWnd, nullptr, TRUE);
}

int BarWidth() {
    return 980;
}

int ScreenLogical() {
    POINT origin{};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    UINT dpi = 96;
    using GetDpi = HRESULT (WINAPI *)(HMONITOR, int, UINT *, UINT *);
    auto getDpi = reinterpret_cast<GetDpi>(GetProcAddress(GetModuleHandleW(L"shcore.dll"), "GetDpiForMonitor"));
    UINT dx = 96;
    UINT dy = 96;
    if (getDpi && monitor && SUCCEEDED(getDpi(monitor, 0, &dx, &dy)) && dx >= 96 && dx <= 480) dpi = dx;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    int pixels = GetSystemMetrics(SM_CYSCREEN);
    if (monitor && GetMonitorInfoW(monitor, &info)) pixels = info.rcMonitor.bottom - info.rcMonitor.top;
    const int logicalH = MulDiv(pixels, 96, static_cast<int>(dpi));
    if (logicalH >= 2000) return 20;
    if (logicalH >= 1300) return 18;
    if (logicalH >= 1000) return 17;
    return 16;
}

int CandidateRequestSize() {
    return g_fontAuto ? 0 : g_fontSize;
}
}

void PlaceToolbar();

void UiShowClipboard() {
    ShowClipboardPanel();
}

void UiHideSymbols() {
    if (g_symbols) {
        KillTimer(g_symbols, 3);
        ShowWindow(g_symbols, SW_HIDE);
    }
}

void UiSymbolClose() {
    UiHideSymbols();
    if (g_handler) g_handler->ExitVMode();
}

void UiShowSymbols() {
    EnsureClasses();
    PlaceToolbar();
    if (!g_symbols) return;
    if (g_symbolTab < 0 || g_symbolTab >= kSymbolPageCount) g_symbolTab = 0;
    if (g_symbolPick < 0) g_symbolPick = 0;
    const int count = kSymbolPages[g_symbolTab].count < kSymbolCols * 5 ? kSymbolPages[g_symbolTab].count : kSymbolCols * 5;
    if (g_symbolPick >= count) g_symbolPick = 0;
    int rows = (count + kSymbolCols - 1) / kSymbolCols;
    if (rows < 2) rows = 2;
    g_symbolFit = 100;
    int width = kSymbolCols * SymbolCell() + Sym(24);
    int height = SymbolTabH() + Sym(16) + rows * SymbolCell() + Sym(40);
    RECT fitWork{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &fitWork, 0);
    const int maxW = (fitWork.right - fitWork.left) * 92 / 100;
    const int maxH = (fitWork.bottom - fitWork.top) * 82 / 100;
    if ((maxW > 240 && width > maxW) || (maxH > 180 && height > maxH)) {
        int fit = 100;
        if (width > maxW && width > 0) fit = maxW * 100 / width;
        if (height > maxH && height > 0) {
            const int fitH = maxH * 100 / height;
            if (fitH < fit) fit = fitH;
        }
        if (fit < 72) fit = 72;
        g_symbolFit = fit;
        width = kSymbolCols * SymbolCell() + Sym(24);
        height = SymbolTabH() + Sym(16) + rows * SymbolCell() + Sym(40);
    }
    PlaceByCandidate(g_symbols, width, height);
    if (!g_symbolPosKnown) {
        wchar_t appdata[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) {
            FILE *file = nullptr;
            if (_wfopen_s(&file, (std::wstring(appdata) + L"\\TRIME\\symbol.pos").c_str(), L"r") == 0 && file) {
                if (fwscanf_s(file, L"%d %d", &g_symbolX, &g_symbolY) == 2) g_symbolPosKnown = true;
                fclose(file);
            }
        }
    }
    if (g_symbolPosKnown) {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        if (g_symbolX + width > work.right) g_symbolX = work.right - width;
        if (g_symbolY + height > work.bottom) g_symbolY = work.bottom - height;
        if (g_symbolX < work.left) g_symbolX = work.left;
        if (g_symbolY < work.top) g_symbolY = work.top;
        SetWindowPos(g_symbols, HWND_TOPMOST, g_symbolX, g_symbolY, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    SetWindowRgn(g_symbols, CreateRoundRectRgn(0, 0, width + 1, height + 1, 16, 16), TRUE);
    SetTimer(g_symbols, 3, 50, nullptr);
    InvalidateRect(g_symbols, nullptr, TRUE);
}

void UiSymbolMove(int dx, int dy) {
    if (g_symbolTab < 0 || g_symbolTab >= kSymbolPageCount) return;
    const int count = kSymbolPages[g_symbolTab].count < kSymbolCols * 5 ? kSymbolPages[g_symbolTab].count : kSymbolCols * 5;
    if (count <= 0) return;
    if (g_symbolPick < 0 || g_symbolPick >= count) g_symbolPick = 0;
    int column = g_symbolPick % kSymbolCols + dx;
    int row = g_symbolPick / kSymbolCols + dy;
    const int rows = (count + kSymbolCols - 1) / kSymbolCols;
    if (column < 0) column = 0;
    if (column >= kSymbolCols) column = kSymbolCols - 1;
    if (row < 0) row = 0;
    if (row >= rows) row = rows - 1;
    int next = row * kSymbolCols + column;
    if (next >= count) next = count - 1;
    g_symbolPick = next;
    g_symbolHover = next;
    if (g_symbols) InvalidateRect(g_symbols, nullptr, FALSE);
}

bool UiSymbolCommitActive() {
    return UiSymbolPick(g_symbolPick >= 0 ? g_symbolPick : 0);
}

void UiSymbolShift(int delta) {
    g_symbolTab = (g_symbolTab + delta + kSymbolPageCount) % kSymbolPageCount;
    g_symbolHover = -1;
    g_symbolPick = 0;
    UiShowSymbols();
}

bool UiSymbolPick(int index) {
    if (g_symbolTab < 0 || g_symbolTab >= kSymbolPageCount) return false;
    const SymbolPage &page = kSymbolPages[g_symbolTab];
    if (!g_handler || index < 0 || index >= page.count) return false;
    const wchar_t *text = page.items[index];
    g_handler->ExitVMode();
    UiHideSymbols();
    g_handler->CommitText(text);
    return true;
}

void UiShowEmoji() {
    EnsureClasses();
    PlaceToolbar();
    if (!g_emoji) return;
    if (IsWindowVisible(g_emoji)) ShowWindow(g_emoji, SW_HIDE);
    else PlaceByCandidate(g_emoji, EmojiW(), EmojiH());
}

bool Hotkey(const char *name) {
    LoadHotkeys();
    if (!name) return false;
    if (strcmp(name, "shift") == 0) return g_keyShift;
    if (strcmp(name, "ctrl") == 0) return g_keyCtrl;
    if (strcmp(name, "width") == 0) return g_keyWidth;
    if (strcmp(name, "punct") == 0) return g_keyPunct;
    if (strcmp(name, "script") == 0) return g_keyScript;
    if (strcmp(name, "minus") == 0) return g_keyMinus;
    if (strcmp(name, "bracket") == 0) return g_keyBracket;
    if (strcmp(name, "comma") == 0) return g_keyComma;
    if (strcmp(name, "tab") == 0) return g_keyTab;
    if (strcmp(name, "semi") == 0) return g_keySemi;
    if (strcmp(name, "sidectrl") == 0) return g_keySideCtrl;
    if (strcmp(name, "vmode") == 0) return g_keyV;
    return false;
}

bool UiCnPunct() { return g_cnPunct; }

void UiSetHandler(CTextService *service) { g_handler = service; }

std::string UiSettingsState() {
    LoadHotkeys();
    LoadBarConfig();
    LoadBarHidden();
    char text[320]{};
    sprintf_s(text, "shift=%d;ctrl=%d;punct=%d;width=%d;script=%d;vmode=%d;hide=%d;mode=%d;bpunct=%d;bwidth=%d;bscript=%d;emoji=%d;cn=%d;fw=%d;predict=%d;learn=%d;mix=%d;custom=%d;fuzzy=%d;fix=%d",
        g_keyShift ? 1 : 0, g_keyCtrl ? 1 : 0, g_keyPunct ? 1 : 0, g_keyWidth ? 1 : 0, g_keyScript ? 1 : 0, g_keyV ? 1 : 0,
        g_barHidden ? 1 : 0, g_showMode ? 1 : 0, g_showPunct ? 1 : 0, g_showWidth ? 1 : 0, g_showScript ? 1 : 0, g_showEmoji ? 1 : 0,
        g_cnPunct ? 1 : 0, g_fullWidth ? 1 : 0, g_optPredict ? 1 : 0, g_optLearn ? 1 : 0, g_optMix ? 1 : 0, g_optCustom ? 1 : 0, g_optFuzzy ? 1 : 0, g_optFix ? 1 : 0);
    return text;
}

void UiToggleNamedHotkey(const char *name) {
    LoadHotkeys();
    bool *flag = nullptr;
    if (strcmp(name, "shift") == 0) flag = &g_keyShift;
    else if (strcmp(name, "ctrl") == 0) flag = &g_keyCtrl;
    else if (strcmp(name, "punct") == 0) flag = &g_keyPunct;
    else if (strcmp(name, "width") == 0) flag = &g_keyWidth;
    else if (strcmp(name, "script") == 0) flag = &g_keyScript;
    else if (strcmp(name, "vmode") == 0) flag = &g_keyV;
    if (!flag) return;
    *flag = !*flag;
    SaveHotkeys();
}

void UiToggleNamedBar(const char *name) {
    LoadBarConfig();
    LoadBarHidden();
    if (strcmp(name, "hide") == 0) g_barHidden = !g_barHidden;
    else if (strcmp(name, "mode") == 0) g_showMode = !g_showMode;
    else if (strcmp(name, "punct") == 0) g_showPunct = !g_showPunct;
    else if (strcmp(name, "width") == 0) g_showWidth = !g_showWidth;
    else if (strcmp(name, "script") == 0) g_showScript = !g_showScript;
    else if (strcmp(name, "emoji") == 0) g_showEmoji = !g_showEmoji;
    else return;
    SaveBarHidden();
    SaveBarConfig();
    RefreshBar();
}

void UiCommitSpoken(int index) {
    if (g_handler && index >= 0 && index < kSpokenCount) g_handler->CommitText(kSpoken[index]);
}

void PlaceToolbar() {
    EnsureClasses();
    LoadBarConfig();
    LoadBarHidden();
    const int span = ToolAlong();
    const int barW = g_barHidden ? UiChip() : (g_vertical ? UiToolH() : span);
    const int barH = g_barHidden ? UiChip() : (g_vertical ? span : UiToolH());
    if (!g_toolKnown) {
        g_toolKnown = true;
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        g_toolX = work.right - barW - 16;
        g_toolY = work.bottom - barH - 16;
        wchar_t appdata[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) {
            std::wstring path = std::wstring(appdata) + L"\\TRIME\\toolbar.pos";
            FILE *file = nullptr;
            if (_wfopen_s(&file, path.c_str(), L"r") == 0 && file) {
                int x = 0;
                int y = 0;
                if (fwscanf_s(file, L"%d %d", &x, &y) == 2) {
                    g_toolX = x;
                    g_toolY = y;
                }
                fclose(file);
            }
        }
    }
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    if (g_toolX < work.left) g_toolX = work.left;
    if (g_toolY < work.top) g_toolY = work.top;
    if (g_toolX > work.right - barW) g_toolX = work.right - barW;
    if (g_toolY > work.bottom - barH) g_toolY = work.bottom - barH;
    if (!g_toolbar) {
        g_toolbar = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kToolClass, L"", WS_POPUP, g_toolX, g_toolY, UiToolSpan(), UiToolH(), nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (g_toolbar) {
            SetTimer(g_toolbar, 1, 350, nullptr);
            if (!g_clipWatch) g_clipWatch = AddClipboardFormatListener(g_toolbar) != FALSE;
        }
    }
    if (!g_emoji) {
        g_emoji = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Emoji", L"", WS_POPUP, g_toolX, g_toolY - 8, EmojiW(), EmojiH(), nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!g_symbols) {
        g_symbols = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Symbols", L"", WS_POPUP, g_toolX, g_toolY - 8, 8 * 52, 4 * 52 + 8, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    if (!g_settings) {
        g_settings = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Settings", L"", WS_POPUP, g_toolX, g_toolY - kSetH - 8, kSetW, kSetH, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    }
    RefreshBar();
}

void UiFollowFocus(bool documentFocused) {
    if (!documentFocused && g_externalBar && g_items.empty()) {
        g_externalBar = false;
        RenderHide();
    }
    if (g_externalBar) {
        if (g_candidates && IsWindowVisible(g_candidates)) ShowWindow(g_candidates, SW_HIDE);
        return;
    }
    const HWND root = documentFocused ? ForegroundRoot() : nullptr;
    const bool left = !documentFocused || (root && g_candidateOwner && root != g_candidateOwner);
    if (left) {
        if (g_candidates && IsWindowVisible(g_candidates)) ShowWindow(g_candidates, SW_HIDE);
        if (g_emoji && IsWindowVisible(g_emoji)) ShowWindow(g_emoji, SW_HIDE);
        if (g_symbols && IsWindowVisible(g_symbols)) ShowWindow(g_symbols, SW_HIDE);
        return;
    }
    if (!g_items.empty() && g_candidates && !IsWindowVisible(g_candidates)) ShowWindow(g_candidates, SW_SHOWNOACTIVATE);
}

int UiCandidateChoice() {
    if (g_hover < 0 || g_hover >= static_cast<int>(g_items.size())) return 0;
    return g_hover;
}

void UiHide() {
    g_externalBar = false;
    RenderHide();
    if (g_candidates) ShowWindow(g_candidates, SW_HIDE);
    if (g_emoji) ShowWindow(g_emoji, SW_HIDE);
    if (g_symbols) ShowWindow(g_symbols, SW_HIDE);
    if (g_toolbar) InvalidateRect(g_toolbar, nullptr, TRUE);
    g_items.clear();
    g_cats.clear();
    g_itemRects.clear();
    g_hover = 0;
    g_candidateOwner = nullptr;
}

void UiShow(const std::vector<std::wstring> &candidates, const std::vector<std::wstring> &categories, const RECT &textArea, int cursor, const std::string &spans) {
    if (candidates.empty()) {
        UiHide();
        return;
    }
    g_items = candidates;
    g_cats = categories;
    g_hover = 0;
    g_lastText = textArea;
    if (RenderCandidates(candidates, textArea, CandidateRequestSize(), cursor, spans)) {
        g_externalBar = true;
        if (g_candidates && IsWindowVisible(g_candidates)) ShowWindow(g_candidates, SW_HIDE);
        return;
    }
    g_externalBar = false;
    EnsureClasses();
    g_items = candidates;
    g_cats = categories;
    g_hover = 0;
    HDC measureDc = GetDC(nullptr);
    HFONT measureFont = CreateFontW(g_fontSize, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ measureOld = SelectObject(measureDc, measureFont);
    int candW = 16;
    for (int i = 0; i < static_cast<int>(candidates.size()); ++i) {
        std::wstring number = std::to_wstring(i + 1);
        SIZE numberSize{};
        SIZE wordSize{};
        GetTextExtentPoint32W(measureDc, number.c_str(), static_cast<int>(number.size()), &numberSize);
        GetTextExtentPoint32W(measureDc, candidates[i].c_str(), static_cast<int>(candidates[i].size()), &wordSize);
        candW += 8 + numberSize.cx + 6 + wordSize.cx + 8 + 12;
    }
    const bool grid = static_cast<int>(candidates.size()) > 9;
    if (grid) {
        int widest = 48;
        const int shown = static_cast<int>(candidates.size() < 36 ? candidates.size() : 36);
        for (int i = 0; i < shown; ++i) {
            SIZE wordSize{};
            GetTextExtentPoint32W(measureDc, candidates[i].c_str(), static_cast<int>(candidates[i].size()), &wordSize);
            const int cell = wordSize.cx + 36;
            if (cell > widest) widest = cell;
        }
        if (widest > 120) widest = 120;
        candW = 16 + 9 * widest + 88;
    }
    SelectObject(measureDc, measureOld);
    DeleteObject(measureFont);
    ReleaseDC(nullptr, measureDc);
    candW += grid ? 0 : 4 + 10 + 4 * 36 + 24;
    if (candW < 280) candW = 280;
    if (candW > 1100) candW = 1100;
    const int gridRows = grid ? ((static_cast<int>(candidates.size()) + 8) / 9) : 1;
    const int candH = grid ? 12 + gridRows * (g_fontSize + 22) : g_fontSize + 36;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int anchorX = textArea.right > textArea.left ? textArea.right : textArea.left;
    int x = anchorX + 2;
    int y = textArea.bottom + 6;
    if (y + candH > work.bottom - 8) y = textArea.top - candH - 6;
    if (y < work.top + 4) y = textArea.bottom + 6;
    if (x + candW > work.right - 8) x = work.right - candW - 8;
    if (x < work.left + 8) x = work.left + 8;
    if (x > anchorX) x = anchorX - 12;
    if (x + candW < anchorX) x = anchorX - candW + 24;
    if (x < work.left + 8) x = work.left + 8;
    g_candidateOwner = ForegroundRoot();
    DWORD ownerPid = 0;
    if (g_candidateOwner) GetWindowThreadProcessId(g_candidateOwner, &ownerPid);
    const HWND ownedBy = ownerPid == GetCurrentProcessId() ? g_candidateOwner : nullptr;
    if (!g_candidates) {
        g_candidates = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, kCandidateClass, L"", WS_POPUP, x, y, candW, candH, ownedBy, nullptr, GetModuleHandleW(nullptr), nullptr);
    } else if (ownedBy) {
        SetWindowLongPtrW(g_candidates, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(ownedBy));
    }
    g_anchor.x = anchorX;
    g_anchor.y = textArea.bottom;
    g_lastText = textArea;
    static int lastX = -10000;
    static int lastY = -10000;
    static int lastW = 0;
    static int lastH = 0;
    const bool wasVisible = IsWindowVisible(g_candidates) != FALSE;
    const bool sizeSame = candW == lastW && candH == lastH;
    if (sizeSame && wasVisible && abs(x - lastX) < 6 && abs(y - lastY) < 6) {
        x = lastX;
        y = lastY;
    } else {
        const UINT flags = SWP_NOACTIVATE | (wasVisible ? SWP_NOZORDER : SWP_SHOWWINDOW);
        SetWindowPos(g_candidates, wasVisible ? HWND_TOP : HWND_TOPMOST, x, y, candW, candH, flags);
        if (!sizeSame) SetWindowRgn(g_candidates, CreateRoundRectRgn(0, 0, candW + 1, candH + 1, 20, 20), FALSE);
        lastX = x;
        lastY = y;
        lastW = candW;
        lastH = candH;
    }
    InvalidateRect(g_candidates, nullptr, FALSE);
    PlaceToolbar();
}

void UiShowBar() {
    PlaceToolbar();
    if (g_toolbar) InvalidateRect(g_toolbar, nullptr, FALSE);
}

void UiSetScheme(bool wubi) {
    g_wubi = wubi;
    if (g_toolbar) InvalidateRect(g_toolbar, nullptr, TRUE);
    if (g_settings) InvalidateRect(g_settings, nullptr, TRUE);
}

void UiApplyGrammar(const std::wstring &flags) {
    std::string text;
    for (wchar_t ch : flags) text.push_back(static_cast<char>(ch));
    auto on = [&](const char *id) {
        return text.find(std::string(id) + "=1") != std::string::npos;
    };
    g_cnPunct = on("cnPunct");
    g_fullWidth = on("fullWidth");
    g_optPredict = on("predict");
    g_optLearn = on("learn");
    g_optMix = on("mixEn");
    g_optCustom = on("custom");
    g_optFuzzy = on("fuzzyZ") && on("fuzzyC") && on("fuzzyS") && on("fuzzyN") && on("fuzzyAng") && on("fuzzyEng") && on("fuzzyIng");
    g_optFix = on("de") && on("typo") && on("punct") && on("fluency") && on("en");
    g_wubi = text.find("scheme=wb") != std::string::npos;
    g_wubiAuto = on("wubiAuto");
    const std::string marker = "size=";
    const size_t at = text.find(marker);
    if (at != std::string::npos) {
        int size = atoi(text.c_str() + at + marker.size());
        if (size <= 0) {
            g_fontAuto = true;
            g_fontSize = ScreenLogical();
        } else {
            g_fontAuto = false;
            if (size < 12) size = 12;
            if (size > 32) size = 32;
            g_fontSize = size;
        }
    }
    if (g_toolbar) InvalidateRect(g_toolbar, nullptr, TRUE);
    if (g_settings) InvalidateRect(g_settings, nullptr, TRUE);
    if (!g_items.empty() && g_externalBar) RenderCandidates(g_items, g_lastText, CandidateRequestSize(), 0);
    else if (g_candidates && IsWindowVisible(g_candidates) && !g_items.empty()) UiShow(g_items, g_cats, g_lastText);
}

void PlaceSettings(int, int) {
    if (!g_settings) return;
    FitSettings();
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = work.left + ((work.right - work.left) - kSetW) / 2;
    int y = work.top + ((work.bottom - work.top) - kSetH) / 2;
    if (x < work.left + 8) x = work.left + 8;
    if (y < work.top + 8) y = work.top + 8;
    const int radius = S(32);
    SetWindowPos(g_settings, HWND_TOPMOST, x, y, kSetW, kSetH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowRgn(g_settings, CreateRoundRectRgn(0, 0, kSetW + 1, kSetH + 1, radius, radius), TRUE);
    InvalidateRect(g_settings, nullptr, TRUE);
}

void UiToggleSettings() {
    if (RenderSettings(g_fontSize)) return;
    PlaceToolbar();
    if (!g_settings) return;
    if (IsWindowVisible(g_settings)) {
        ShowWindow(g_settings, SW_HIDE);
        return;
    }
    RECT tool{};
    GetWindowRect(g_toolbar, &tool);
    PlaceSettings(tool.right - kSetW, tool.top - kSetH - 8);
}

void UiShowNotice(const std::wstring &text, const RECT &anchor) {
    if (text.empty()) return;
    EnsureClasses();
    if (!g_notice) return;
    SetWindowTextW(g_notice, text.c_str());
    HDC dc = GetDC(g_notice);
    HFONT font = CreateFontW(15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, font);
    RECT measure{0, 0, 320, 0};
    DrawTextW(dc, text.c_str(), -1, &measure, DT_CALCRECT | DT_WORDBREAK);
    SelectObject(dc, old);
    DeleteObject(font);
    ReleaseDC(g_notice, dc);
    int width = measure.right - measure.left + 36;
    int height = measure.bottom - measure.top + 48;
    if (width < 180) width = 180;
    if (width > 360) width = 360;
    if (height < 72) height = 72;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = anchor.left > 0 ? anchor.left : work.left + 16;
    int y = anchor.top - height - 8;
    if (y < work.top + 4) y = (anchor.bottom > 0 ? anchor.bottom : anchor.top) + 8;
    if (x + width > work.right - 8) x = work.right - width - 8;
    if (x < work.left + 8) x = work.left + 8;
    SetWindowPos(g_notice, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowRgn(g_notice, CreateRoundRectRgn(0, 0, width + 1, height + 1, 16, 16), TRUE);
    InvalidateRect(g_notice, nullptr, TRUE);
    if (g_noticeTimer) KillTimer(g_notice, g_noticeTimer);
    g_noticeTimer = SetTimer(g_notice, 1, 3600, nullptr);
}

void UiShowSettingsAtCursor() {
    PlaceToolbar();
    if (!g_settings) return;
    if (IsWindowVisible(g_settings)) {
        ShowWindow(g_settings, SW_HIDE);
        return;
    }
    PlaceSettings(0, 0);
}

void UiClose() {
    g_externalBar = false;
    RenderHide();
    if (g_candidates) ShowWindow(g_candidates, SW_HIDE);
    if (g_toolbar) {
        KillTimer(g_toolbar, 1);
        ShowWindow(g_toolbar, SW_HIDE);
    }
    if (g_emoji) ShowWindow(g_emoji, SW_HIDE);
    if (g_settings) ShowWindow(g_settings, SW_HIDE);
    if (g_symbols) {
        KillTimer(g_symbols, 3);
        ShowWindow(g_symbols, SW_HIDE);
    }
    if (g_notice) {
        if (g_noticeTimer) {
            KillTimer(g_notice, g_noticeTimer);
            g_noticeTimer = 0;
        }
        ShowWindow(g_notice, SW_HIDE);
    }
    if (g_clipWnd) ShowWindow(g_clipWnd, SW_HIDE);
    if (g_lang) ShowWindow(g_lang, SW_HIDE);
    HideTip();
}
