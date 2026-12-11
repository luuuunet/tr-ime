#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define __REQUIRED_RPCNDR_H_VERSION__ 475
#define __REQUIRED_RPCSAL_H_VERSION__ 100
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <objbase.h>
#include <uiautomation.h>

#include <algorithm>
#include <string>
#include <vector>

namespace {
HHOOK g_mouse = nullptr;
HWND g_window = nullptr;
HWND g_tip = nullptr;
IUIAutomation *g_ui = nullptr;
POINT g_down{};
bool g_dragging = false;
bool g_selectDrag = false;
int g_clickCount = 0;
DWORD g_lastClick = 0;
DWORD g_lastTick = 0;
std::wstring g_lastText;
UINT_PTR g_tipTimer = 0;

std::string WideToUtf8(const std::wstring &text) {
    if (text.empty()) return "";
    int count = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string &text) {
    if (text.empty()) return L"";
    int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count);
    return out;
}

std::string Escape(const std::string &text) {
    std::string out;
    for (unsigned char ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        if (ch == '\n' || ch == '\r' || ch == '\t') out.push_back(' ');
        else out.push_back(static_cast<char>(ch));
    }
    return out;
}

bool HasHan(const std::wstring &text) {
    int han = 0;
    for (wchar_t ch : text) {
        if (ch >= 0x3400 && ch <= 0x9FFF) han += 1;
    }
    return han >= 2;
}

bool ReadSelection(IUIAutomationElement *element, std::wstring &out) {
    if (!element) return false;
    IUIAutomationTextPattern *pattern = nullptr;
    if (FAILED(element->GetCurrentPatternAs(UIA_TextPatternId, IID_IUIAutomationTextPattern, reinterpret_cast<void **>(&pattern))) || !pattern) return false;
    IUIAutomationTextRangeArray *ranges = nullptr;
    bool ok = false;
    if (SUCCEEDED(pattern->GetSelection(&ranges)) && ranges) {
        int length = 0;
        ranges->get_Length(&length);
        if (length > 0) {
            IUIAutomationTextRange *range = nullptr;
            if (SUCCEEDED(ranges->GetElement(0, &range)) && range) {
                int collapsed = 0;
                range->CompareEndpoints(TextPatternRangeEndpoint_Start, range, TextPatternRangeEndpoint_End, &collapsed);
                if (collapsed != 0) {
                    BSTR text = nullptr;
                    if (SUCCEEDED(range->GetText(400, &text)) && text) {
                        out.assign(text, SysStringLen(text));
                        SysFreeString(text);
                        ok = HasHan(out);
                    }
                }
                range->Release();
            }
        }
        ranges->Release();
    }
    pattern->Release();
    return ok;
}

bool SelectionFromFocus(std::wstring &out) {
    if (!g_ui) return false;
    IUIAutomationElement *element = nullptr;
    if (FAILED(g_ui->GetFocusedElement(&element)) || !element) return false;
    for (int depth = 0; element && depth < 12; ++depth) {
        if (ReadSelection(element, out)) {
            element->Release();
            return true;
        }
        IUIAutomationTreeWalker *walker = nullptr;
        IUIAutomationElement *parent = nullptr;
        if (SUCCEEDED(g_ui->get_ControlViewWalker(&walker)) && walker) {
            walker->GetParentElement(element, &parent);
            walker->Release();
        }
        element->Release();
        element = parent;
    }
    if (element) element->Release();
    return false;
}

bool SafeToCopy() {
    HWND hwnd = GetForegroundWindow();
    wchar_t cls[160]{};
    GetClassNameW(hwnd, cls, 160);
    const wchar_t *allowed[] = {L"Chrome_WidgetWin_1", L"MozillaWindowClass", L"Notepad", L"OpusApp", L"XLMAIN", L"PPTFrameClass", L"ApplicationFrameWindow"};
    for (const wchar_t *name : allowed) {
        if (wcsstr(cls, name)) return true;
    }
    wchar_t title[240]{};
    GetWindowTextW(hwnd, title, 240);
    return wcsstr(title, L"流放之路") == nullptr && wcsstr(cls, L"Edit") != nullptr;
}

std::wstring ClipboardText() {
    if (!OpenClipboard(nullptr)) return L"";
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    std::wstring out;
    if (data) {
        const wchar_t *text = static_cast<const wchar_t *>(GlobalLock(data));
        if (text) out = text;
        GlobalUnlock(data);
    }
    CloseClipboard();
    return out;
}

std::wstring g_selfClip;
DWORD g_selfTick = 0;
DWORD g_clipSeq = 0;
std::vector<std::wstring> g_clips;

std::wstring ClipFile() {
    wchar_t appdata[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) return L"";
    std::wstring dir = std::wstring(appdata) + L"\\TRIME";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\clipboard.txt";
}

std::wstring UnescapeClip(const std::string &text) {
    std::string raw;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            char next = text[++i];
            raw.push_back(next == 'n' ? '\n' : next);
        } else raw.push_back(text[i]);
    }
    return Utf8ToWide(raw);
}

std::string EscapeClip(const std::wstring &text) {
    std::string utf8 = WideToUtf8(text);
    std::string out;
    for (unsigned char ch : utf8) {
        if (ch == '\\') out += "\\\\";
        else if (ch == '\n') out += "\\n";
        else if (ch == '\r') continue;
        else out.push_back(static_cast<char>(ch));
    }
    return out;
}

void LoadClips() {
    g_clips.clear();
    std::wstring path = ClipFile();
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    std::string data;
    char buffer[4096];
    size_t count = 0;
    while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) data.append(buffer, count);
    fclose(file);
    size_t at = 0;
    while (at < data.size() && g_clips.size() < 30) {
        size_t end = data.find('\n', at);
        if (end == std::string::npos) end = data.size();
        std::string line = data.substr(at, end - at);
        at = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        g_clips.push_back(UnescapeClip(line));
    }
}

void SaveClips() {
    std::wstring path = ClipFile();
    if (path.empty()) return;
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    for (const std::wstring &item : g_clips) {
        std::string line = EscapeClip(item);
        fwrite(line.data(), 1, line.size(), file);
        fputc('\n', file);
    }
    fclose(file);
}

void RememberClip(const std::wstring &incoming) {
    std::wstring text;
    for (wchar_t ch : incoming) {
        if (ch == L'\r') continue;
        text.push_back(ch);
    }
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\n' || text.front() == L'\t')) text.erase(text.begin());
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\n' || text.back() == L'\t')) text.pop_back();
    if (text.size() < 2 || text.size() > 2000 || text == L"\uE000") return;
    if (text == g_selfClip && GetTickCount() - g_selfTick < 2000) return;
    if (g_clips.empty()) LoadClips();
    g_clips.erase(std::remove(g_clips.begin(), g_clips.end(), text), g_clips.end());
    g_clips.insert(g_clips.begin(), text);
    if (g_clips.size() > 30) g_clips.resize(30);
    SaveClips();
}

void WatchClipboard() {
    DWORD seq = GetClipboardSequenceNumber();
    if (seq == 0 || seq == g_clipSeq) return;
    g_clipSeq = seq;
    RememberClip(ClipboardText());
}

void SetClipboardText(const std::wstring &text) {
    g_selfClip = text;
    g_selfTick = GetTickCount();
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void *dest = GlobalLock(memory);
        if (dest) {
            memcpy(dest, text.c_str(), bytes);
            GlobalUnlock(memory);
            SetClipboardData(CF_UNICODETEXT, memory);
        }
    }
    CloseClipboard();
}

bool CopySelection(std::wstring &) {
    return false;
}

std::wstring Field(const std::string &json, const char *key) {
    const std::string token = std::string("\"") + key + "\":\"";
    size_t pos = json.find(token);
    if (pos == std::string::npos) return L"";
    pos += token.size();
    std::string value;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1 < json.size()) {
            const char next = json[pos + 1];
            if (next == 'n') value.push_back('\n');
            else if (next == 'r') value.push_back('\r');
            else if (next == 't') value.push_back('\t');
            else value.push_back(next);
            pos += 2;
            continue;
        }
        value.push_back(json[pos]);
        ++pos;
    }
    return Utf8ToWide(value);
}

std::wstring JoinCandidates(const std::string &json) {
    size_t pos = json.find("\"candidates\":");
    if (pos == std::string::npos) return L"";
    pos = json.find('[', pos);
    if (pos == std::string::npos) return L"";
    ++pos;
    std::wstring joined;
    int count = 0;
    while (pos < json.size() && json[pos] != ']' && count < 6) {
        while (pos < json.size() && json[pos] != '"' && json[pos] != ']') ++pos;
        if (pos >= json.size() || json[pos] != '"') break;
        ++pos;
        std::string word;
        while (pos < json.size() && json[pos] != '"') {
            word.push_back(json[pos]);
            ++pos;
        }
        if (pos < json.size() && json[pos] == '"') ++pos;
        if (word.empty()) continue;
        if (!joined.empty()) joined += L"、";
        joined += Utf8ToWide(word);
        count += 1;
    }
    return joined;
}

void ShowTip(const std::wstring &text, POINT anchor) {
    if (!g_tip || text.empty()) return;
    SetWindowTextW(g_tip, text.c_str());
    HDC dc = GetDC(g_tip);
    HFONT font = CreateFontW(22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, font);
    RECT measure{0, 0, 760, 80};
    DrawTextW(dc, text.c_str(), -1, &measure, DT_CALCRECT | DT_WORDBREAK);
    SelectObject(dc, old);
    DeleteObject(font);
    ReleaseDC(g_tip, dc);
    int width = measure.right - measure.left + 36;
    int height = measure.bottom - measure.top + 28;
    if (width < 220) width = 220;
    if (height < 64) height = 64;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = anchor.x + 18;
    int y = anchor.y + 18;
    if (x + width > work.right - 8) x = work.right - width - 8;
    if (y + height > work.bottom - 8) y = anchor.y - height - 12;
    SetWindowPos(g_tip, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetWindowRgn(g_tip, CreateRoundRectRgn(0, 0, width + 1, height + 1, 16, 16), TRUE);
    InvalidateRect(g_tip, nullptr, TRUE);
    if (g_tipTimer) KillTimer(g_window, g_tipTimer);
    g_tipTimer = SetTimer(g_window, 2, 3600, nullptr);
}

bool AskBroker(const char *key, const std::wstring &text, std::string &response) {
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return false;
    DWORD timeout = 800;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(47321);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    if (connect(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        closesocket(sock);
        return false;
    }
    std::string line = std::string("{\"pid\":0,\"key\":\"") + key + "\",\"text\":\"" + Escape(WideToUtf8(text)) + "\"}\n";
    send(sock, line.data(), static_cast<int>(line.size()), 0);
    response.clear();
    char buffer[8192];
    while (response.find('\n') == std::string::npos && response.size() < 65536) {
        int count = recv(sock, buffer, sizeof(buffer), 0);
        if (count <= 0) break;
        response.append(buffer, count);
    }
    closesocket(sock);
    return response.find('\n') != std::string::npos;
}

HWND FocusedControl(HWND root) {
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    DWORD thread = root ? GetWindowThreadProcessId(root, nullptr) : 0;
    if (thread && GetGUIThreadInfo(thread, &info) && info.hwndFocus) return info.hwndFocus;
    return root;
}

bool ReplaceSelection(HWND root, const std::wstring &text) {
    if (!root || text.empty()) return false;
    HWND focus = FocusedControl(root);
    wchar_t cls[120]{};
    GetClassNameW(focus, cls, 120);
    const bool edit = wcscmp(cls, L"Edit") == 0 || wcsstr(cls, L"RichEdit") != nullptr;
    if (edit && (GetWindowLongW(focus, GWL_STYLE) & ES_PASSWORD)) return false;
    if (edit) {
        SendMessageW(focus, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
        return true;
    }
    return false;
}

void LearnSelection(bool forceCopy) {
    if (!forceCopy && (GetKeyState(VK_CONTROL) & 0x8000)) return;
    HWND root = GetForegroundWindow();
    std::wstring text;
    const bool picked = SelectionFromFocus(text);
    if (!picked && (forceCopy || g_selectDrag || g_clickCount >= 2) && SafeToCopy()) {
        if (!CopySelection(text)) return;
    } else if (!picked) return;
    if (text.size() > 400) text.resize(400);
    if (text.size() < 2) return;
    DWORD now = GetTickCount();
    if (text == g_lastText && now - g_lastTick < 8000) return;
    g_lastText = text;
    g_lastTick = now;
    std::wstring tip;
    std::string fixed;
    if (AskBroker("fix", text, fixed)) {
        std::wstring corrected = Field(fixed, "commit");
        std::wstring changes = JoinCandidates(fixed);
        std::wstring still;
        const bool sameSelection = !SelectionFromFocus(still) || still == text;
        if (!corrected.empty() && corrected != text && !changes.empty() && sameSelection && GetForegroundWindow() == root) {
            const bool wrote = ReplaceSelection(root, corrected);
            for (wchar_t &ch : changes) {
                if (ch == L'、') ch = L'\n';
            }
            tip = wrote ? L"已修正" : L"建议修正";
            tip += L"\n" + changes;
        }
    }
    if (tip.empty()) return;
    POINT cursor{};
    GetCursorPos(&cursor);
    ShowTip(tip, cursor);
}

LRESULT CALLBACK TipProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect;
        GetClientRect(hwnd, &rect);
        HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &rect, background);
        DeleteObject(background);
        HBRUSH accent = CreateSolidBrush(RGB(7, 193, 96));
        RECT bar{0, 0, 4, rect.bottom};
        FillRect(dc, &bar, accent);
        DeleteObject(accent);
        HPEN border = CreatePen(PS_SOLID, 1, RGB(226, 226, 228));
        HGDIOBJ oldPen = SelectObject(dc, border);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 0, 0, rect.right - 1, rect.bottom - 1, 16, 16);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(32, 32, 32));
        HFONT font = CreateFontW(22, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HGDIOBJ old = SelectObject(dc, font);
        wchar_t text[512]{};
        GetWindowTextW(hwnd, text, 512);
        RECT pad{12, 8, rect.right - 12, rect.bottom - 8};
        DrawTextW(dc, text, -1, &pad, DT_LEFT | DT_VCENTER | DT_WORDBREAK);
        SelectObject(dc, old);
        DeleteObject(font);
        EndPaint(hwnd, &paint);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK MouseProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        const MSLLHOOKSTRUCT *hook = reinterpret_cast<MSLLHOOKSTRUCT *>(lParam);
        if (wParam == WM_LBUTTONDOWN) {
            g_down = hook->pt;
            g_dragging = true;
        } else if (wParam == WM_LBUTTONUP) {
            wchar_t underClass[80]{};
            HWND under = WindowFromPoint(hook->pt);
            if (under) GetClassNameW(under, underClass, 80);
            const bool wasDragging = g_dragging;
            g_dragging = false;
            if (wcscmp(underClass, L"TRIME.LearnTip") == 0) return CallNextHookEx(g_mouse, code, wParam, lParam);
            const int dx = hook->pt.x - g_down.x;
            const int dy = hook->pt.y - g_down.y;
            const DWORD now = GetTickCount();
            if (now - g_lastClick < GetDoubleClickTime() + 120) g_clickCount += 1;
            else g_clickCount = 1;
            g_lastClick = now;
            g_selectDrag = wasDragging && dx * dx + dy * dy > 36;
            if (g_selectDrag || g_clickCount >= 2) PostMessageW(g_window, WM_APP + 1, 0, 0);
        }
    }
    return CallNextHookEx(g_mouse, code, wParam, lParam);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_APP + 1) {
        SetTimer(hwnd, 1, 140, nullptr);
        return 0;
    }
    if (msg == WM_TIMER && wParam == 1) {
        KillTimer(hwnd, 1);
        LearnSelection(false);
        return 0;
    }
    if (msg == WM_TIMER && wParam == 3) {
        WatchClipboard();
        return 0;
    }
    if (msg == WM_TIMER && wParam == g_tipTimer) {
        KillTimer(hwnd, g_tipTimer);
        g_tipTimer = 0;
        ShowWindow(g_tip, SW_HIDE);
        return 0;
    }
    if (msg == WM_HOTKEY) {
        LearnSelection(true);
        return 0;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\TRIME.Learn");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_IUIAutomation, reinterpret_cast<void **>(&g_ui)))) g_ui = nullptr;
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
    WNDCLASSEXW hidden{};
    hidden.cbSize = sizeof(hidden);
    hidden.lpfnWndProc = WndProc;
    hidden.hInstance = instance;
    hidden.lpszClassName = L"TRIME.LearnHost";
    RegisterClassExW(&hidden);
    g_window = CreateWindowExW(0, L"TRIME.LearnHost", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    WNDCLASSEXW tip{};
    tip.cbSize = sizeof(tip);
    tip.lpfnWndProc = TipProc;
    tip.hInstance = instance;
    tip.hCursor = LoadCursor(nullptr, IDC_ARROW);
    tip.lpszClassName = L"TRIME.LearnTip";
    RegisterClassExW(&tip);
    g_tip = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.LearnTip", L"", WS_POPUP, 0, 0, 280, 72, nullptr, nullptr, instance, nullptr);
    g_clipSeq = GetClipboardSequenceNumber();
    SetTimer(g_window, 3, 500, nullptr);
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (g_mouse) UnhookWindowsHookEx(g_mouse);
    if (g_ui) g_ui->Release();
    WSACleanup();
    CoUninitialize();
    return 0;
}
