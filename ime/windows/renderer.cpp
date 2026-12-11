#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <d2d1.h>
#include <d2d1_3.h>
#include <d3d11.h>
#include <dxgi.h>
#include <shlwapi.h>
#include <dwrite.h>
#include <wincodec.h>
#include <commdlg.h>
#include <imm.h>
#include <utility>

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>
#include <commctrl.h>

namespace {
constexpr COLORREF kGreen = RGB(7, 193, 96);
constexpr COLORREF kPaper = RGB(232, 245, 237);
constexpr COLORREF kInk = RGB(23, 48, 36);
constexpr UINT WM_LINE = WM_APP + 3;
constexpr UINT WM_TRAY = WM_APP + 21;
void ToggleGamePad();

HWND g_cand = nullptr;
HWND g_tray = nullptr;
UINT g_taskbarCreated = 0;
HICON g_modeIcon = nullptr;
HICON g_cacheZh = nullptr;
HICON g_cacheEn = nullptr;
bool g_cacheValid = false;
bool g_cacheLight = true;
int g_modePid = 0;
struct ModePid {
    int pid = 0;
    bool english = false;
};
std::vector<ModePid> g_modePids;
bool g_modeEnglish = false;
bool g_modeShown = false;
bool g_modeLight = true;
bool g_applyingIcon = false;
bool g_iconPending = false;
bool g_iconPendingEnglish = false;
HWND g_settings = nullptr;
HWND g_emWnd = nullptr;
std::vector<std::wstring> g_items;
std::vector<int> g_spans;
int g_cursor = 0;
std::vector<RECT> g_hits;
RECT g_up{};
RECT g_down{};
RECT g_face{};
int g_pid = 0;
int g_showPid = 0;
HWND g_owner = nullptr;
int g_font = 16;
bool g_autoFont = true;
int g_dpi = 96;
bool g_aware = false;
int g_page = 0;
int g_barPage = 0;
int g_barPages = 1;
RECT g_scroll{};
bool g_hotOn[6] = {true, false, true, false, false, true};
bool g_barOn = true;
bool g_tileOn[5] = {true, true, true, true, true};
constexpr int kSetW = 1120;
constexpr int kSetH = 820;
constexpr int kNav = 300;
bool g_sliding = false;
int g_x = 200;
int g_y = 200;
int g_textRight = 0;
int g_textTop = 0;
bool g_on[8] = {true, false, false, true, true, true, true, true};
const wchar_t *kNames[] = {L"中文标点", L"全角", L"词语联想", L"自学习", L"英文候选", L"自定义短语", L"模糊音", L"自动纠错"};
const char *kIds[] = {"cnPunct", "fullWidth", "predict", "learn", "mixEn", "custom", "fuzzy", "fix"};

std::wstring FromUtf8(const std::string &text) {
    if (text.empty()) return L"";
    int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count);
    return out;
}

void ShowEmojiPanel();
void ToggleEmojiPanel();
void HideEmojiPanel();
void ShowModeIcon(bool english);
void HideModeIcon();
void ShowModeIcon(bool english);
std::wstring ExeDir();

bool ProcessAlive(int pid) {
    if (pid <= 0) return false;
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!proc) return false;
    DWORD code = 0;
    const bool alive = GetExitCodeProcess(proc, &code) && code == STILL_ACTIVE;
    CloseHandle(proc);
    return alive;
}

void PruneDeadModePids() {
    g_modePids.erase(std::remove_if(g_modePids.begin(), g_modePids.end(), [](const ModePid &item) { return !ProcessAlive(item.pid); }), g_modePids.end());
    if (g_modePid && !ProcessAlive(g_modePid)) g_modePid = g_modePids.empty() ? 0 : g_modePids.back().pid;
}

bool OwnWindow(HWND hwnd) {
    wchar_t cls[32]{};
    if (!hwnd || !GetClassNameW(hwnd, cls, 32)) return false;
    return wcsncmp(cls, L"TRIME.", 6) == 0;
}

void SyncModeIcon() {
    PruneDeadModePids();
    HWND fg = GetForegroundWindow();
    if (OwnWindow(fg)) return;
    DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    const int id = static_cast<int>(pid);
    const auto it = std::find_if(g_modePids.begin(), g_modePids.end(), [&](const ModePid &item) { return item.pid == id; });
    if (it == g_modePids.end()) {
        HideModeIcon();
        return;
    }
    g_modePid = it->pid;
    ShowModeIcon(it->english);
}

std::string JsonEscape(const std::string &text) {
    std::string out;
    out.reserve(text.size());
    for (unsigned char ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        if (ch == '\n' || ch == '\r') continue;
        out.push_back(static_cast<char>(ch));
    }
    return out;
}

bool TrySendClickToPid(int pid, const std::string &key) {
    if (pid <= 0) return false;
    wchar_t name[96]{};
    swprintf_s(name, L"\\\\.\\pipe\\TRIME-CLICK-%d", pid);
    HANDLE pipe = CreateFileW(name, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe == INVALID_HANDLE_VALUE) return false;
    std::string line = std::string("{\"key\":\"") + JsonEscape(key) + "\"}\n";
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    DWORD wrote = 0;
    bool ok = false;
    if (WriteFile(pipe, line.data(), static_cast<DWORD>(line.size()), &wrote, &ov)) {
        ok = wrote == line.size();
    } else if (GetLastError() == ERROR_IO_PENDING && ov.hEvent) {
        if (WaitForSingleObject(ov.hEvent, 150) == WAIT_OBJECT_0) {
            ok = GetOverlappedResult(pipe, &ov, &wrote, FALSE) && wrote == line.size();
        } else {
            CancelIo(pipe);
        }
    }
    if (ov.hEvent) CloseHandle(ov.hEvent);
    CloseHandle(pipe);
    return ok;
}

bool SendToActiveIme(const std::string &key) {
    PruneDeadModePids();
    HWND fg = GetForegroundWindow();
    if (fg) {
        DWORD fgPid = 0;
        GetWindowThreadProcessId(fg, &fgPid);
        if (fgPid && fgPid != GetCurrentProcessId() && TrySendClickToPid(static_cast<int>(fgPid), key)) return true;
    }
    if (g_modePid && TrySendClickToPid(g_modePid, key)) return true;
    for (auto it = g_modePids.rbegin(); it != g_modePids.rend(); ++it) {
        if (it->pid != g_modePid && TrySendClickToPid(it->pid, key)) {
            g_modePid = it->pid;
            return true;
        }
    }
    return false;
}

void SendClick(const std::string &key) {
    if (key == "lang") {
        SendToActiveIme(key);
        return;
    }
    TrySendClickToPid(g_pid, key);
}

bool TaskbarUsesLightTheme() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_READ, &key) != ERROR_SUCCESS) return true;
    DWORD value = 1;
    DWORD size = sizeof(value);
    RegQueryValueExW(key, L"SystemUsesLightTheme", nullptr, nullptr, reinterpret_cast<BYTE *>(&value), &size);
    RegCloseKey(key);
    return value != 0;
}

const char *kModeSvgZh =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"128\" height=\"128\" viewBox=\"0 0 1024 1024\">"
    "<path fill=\"#COLOR\" d=\"M160 144a32 32 0 0 0-32 32V864a32 32 0 0 0 32 32h688a32 32 0 0 0 32-32V176a32 32 0 0 0-32-32H160z m0-64h688a96 96 0 0 1 96 96V864a96 96 0 0 1-96 96H160a96 96 0 0 1-96-96V176a96 96 0 0 1 96-96z\"/>"
    "<path fill=\"#COLOR\" d=\"M482.176 262.272h59.616v94.4h196v239.072h-196v184.416h-59.616v-184.416H286.72v-239.04h195.456V262.24z m-137.504 277.152h137.504v-126.4H344.64v126.4z m197.12 0h138.048v-126.4H541.76v126.4z\"/>"
    "</svg>";

const char *kModeSvgEn =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"128\" height=\"128\" viewBox=\"0 0 1024 1024\">"
    "<path fill=\"#COLOR\" d=\"M229.248 704V337.504h271.744v61.984h-197.76v81.28h184v61.76h-184v99.712h204.768V704h-278.72z m550.496 0h-70.24v-135.488c0-28.672-1.504-47.232-4.48-55.648a39.04 39.04 0 0 0-14.656-19.616 41.792 41.792 0 0 0-24.384-7.008c-12.16 0-23.04 3.328-32.736 10.016-9.664 6.656-16.32 15.488-19.872 26.496-3.584 11.008-5.376 31.36-5.376 60.992V704h-70.24v-265.504h65.248v39.008c23.168-30.016 52.32-44.992 87.488-44.992 15.52 0 29.664 2.784 42.496 8.352 12.832 5.6 22.56 12.704 29.12 21.376 6.592 8.672 11.2 18.496 13.76 29.504 2.56 11.008 3.872 26.752 3.872 47.264V704z\"/>"
    "<path fill=\"#COLOR\" d=\"M160 144a32 32 0 0 0-32 32V864a32 32 0 0 0 32 32h688a32 32 0 0 0 32-32V176a32 32 0 0 0-32-32H160z m0-64h688a96 96 0 0 1 96 96V864a96 96 0 0 1-96 96H160a96 96 0 0 1-96-96V176a96 96 0 0 1 96-96z\"/>"
    "</svg>";

HICON IconFromSvg(const char *svgTemplate) {
    const bool light = TaskbarUsesLightTheme();
    std::string svg = svgTemplate;
    const std::string color = light ? "#000000" : "#FFFFFF";
    for (size_t at = 0; (at = svg.find("#COLOR", at)) != std::string::npos; ) {
        svg.replace(at, 6, color);
        at += color.size();
    }
    const int size = 128;
    ID3D11Device *device3d = nullptr;
    ID3D11DeviceContext *deviceContext = nullptr;
    D3D_FEATURE_LEVEL level{};
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &device3d, &level, &deviceContext))) return nullptr;
    IDXGIDevice *dxgi = nullptr;
    device3d->QueryInterface(IID_PPV_ARGS(&dxgi));
    ID2D1Factory5 *factory = nullptr;
    D2D1_FACTORY_OPTIONS options{};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory5), &options, reinterpret_cast<void **>(&factory))) || !factory) {
        if (dxgi) dxgi->Release();
        deviceContext->Release();
        device3d->Release();
        return nullptr;
    }
    ID2D1Device4 *device2d = nullptr;
    if (dxgi) factory->CreateDevice(dxgi, &device2d);
    ID2D1DeviceContext4 *drawn = nullptr;
    if (device2d) device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &drawn);
    ID2D1DeviceContext5 *context = nullptr;
    if (drawn) drawn->QueryInterface(IID_PPV_ARGS(&context));
    HICON icon = nullptr;
    ID3D11Texture2D *tex = nullptr;
    IDXGISurface *surface = nullptr;
    ID2D1Bitmap1 *target = nullptr;
    IStream *stream = nullptr;
    ID2D1SvgDocument *document = nullptr;
    ID3D11Texture2D *staging = nullptr;
    if (context && device3d) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = size;
        desc.Height = size;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        device3d->CreateTexture2D(&desc, nullptr, &tex);
        if (tex) tex->QueryInterface(IID_PPV_ARGS(&surface));
        if (surface) {
            D2D1_BITMAP_PROPERTIES1 props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
            context->CreateBitmapFromDxgiSurface(surface, &props, &target);
        }
        stream = SHCreateMemStream(reinterpret_cast<const BYTE *>(svg.data()), static_cast<UINT>(svg.size()));
        if (stream) context->CreateSvgDocument(stream, D2D1::SizeF(static_cast<float>(size), static_cast<float>(size)), &document);
        if (target && document) {
            context->SetTarget(target);
            context->BeginDraw();
            context->Clear(D2D1::ColorF(0, 0, 0, 0));
            context->DrawSvgDocument(document);
            if (SUCCEEDED(context->EndDraw())) {
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            device3d->CreateTexture2D(&desc, nullptr, &staging);
            if (staging && deviceContext) {
                deviceContext->CopyResource(staging, tex);
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (SUCCEEDED(deviceContext->Map(staging, 0, D3D11_MAP_READ, 0, &mapped)) && mapped.pData) {
                    BITMAPINFO info{};
                    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    info.bmiHeader.biWidth = size;
                    info.bmiHeader.biHeight = -size;
                    info.bmiHeader.biPlanes = 1;
                    info.bmiHeader.biBitCount = 32;
                    void *bits = nullptr;
                    HDC screen = GetDC(nullptr);
                    HBITMAP color = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                    ReleaseDC(nullptr, screen);
                    if (color && bits) {
                        auto *dst = static_cast<BYTE *>(bits);
                        auto *src = static_cast<BYTE *>(mapped.pData);
                        for (int y = 0; y < size; ++y) memcpy(dst + static_cast<size_t>(y) * size * 4, src + static_cast<size_t>(y) * mapped.RowPitch, static_cast<size_t>(size) * 4);
                        const int maskStride = ((size + 31) / 32) * 4;
                        std::vector<BYTE> maskBits(static_cast<size_t>(maskStride) * size, 0xFF);
                        auto *pixels = static_cast<DWORD *>(bits);
                        int opaque = 0;
                        for (int y = 0; y < size; ++y) {
                            const int maskRow = size - 1 - y;
                            for (int x = 0; x < size; ++x) {
                                const int alpha = static_cast<int>((pixels[y * size + x] >> 24) & 255);
                                if (alpha > 24) {
                                    ++opaque;
                                    maskBits[static_cast<size_t>(maskRow) * maskStride + x / 8] &= static_cast<BYTE>(~(0x80 >> (x % 8)));
                                }
                            }
                        }
                        if (opaque > 32) {
                            HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());
                            ICONINFO iconInfo{TRUE, 0, 0, mask, color};
                            icon = CreateIconIndirect(&iconInfo);
                            DeleteObject(mask);
                        }
                    }
                    if (color) DeleteObject(color);
                    deviceContext->Unmap(staging, 0);
                }
            }
            }
        }
    }
    if (document) document->Release();
    if (stream) stream->Release();
    if (target) target->Release();
    if (surface) surface->Release();
    if (staging) staging->Release();
    if (tex) tex->Release();
    if (context) context->Release();
    if (drawn) drawn->Release();
    if (device2d) device2d->Release();
    if (factory) factory->Release();
    if (dxgi) dxgi->Release();
    if (deviceContext) deviceContext->Release();
    if (device3d) device3d->Release();
    return icon;
}

void ReleaseModeCache() {
    if (g_cacheZh) DestroyIcon(g_cacheZh);
    if (g_cacheEn) DestroyIcon(g_cacheEn);
    g_cacheZh = nullptr;
    g_cacheEn = nullptr;
    g_cacheValid = false;
}

HICON MakeModeIcon(bool english) {
    const bool light = TaskbarUsesLightTheme();
    if (!g_cacheValid || g_cacheLight != light) {
        ReleaseModeCache();
        g_cacheZh = IconFromSvg(kModeSvgZh);
        g_cacheEn = IconFromSvg(kModeSvgEn);
        g_cacheLight = light;
        g_cacheValid = g_cacheZh || g_cacheEn;
    }
    HICON src = english ? g_cacheEn : g_cacheZh;
    if (!src) src = english ? g_cacheZh : g_cacheEn;
    if (src) {
        HICON copy = CopyIcon(src);
        if (copy) return copy;
    }
    HICON big = nullptr;
    HICON little = nullptr;
    std::wstring iconPath = ExeDir() + L"\\tr.ico";
    if (GetFileAttributesW(iconPath.c_str()) == INVALID_FILE_ATTRIBUTES) iconPath = ExeDir() + L"\\..\\tr.ico";
    ExtractIconExW(iconPath.c_str(), 0, &big, &little, 1);
    if (big && little) DestroyIcon(little);
    return big ? big : little;
}

void PromoteModeIcon() {
    HKEY root = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\NotifyIconSettings", 0, KEY_READ | KEY_WRITE, &root) != ERROR_SUCCESS) return;
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    DWORD index = 0;
    wchar_t name[80]{};
    DWORD nameLen = 80;
    while (RegEnumKeyExW(root, index, name, &nameLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
        HKEY item = nullptr;
        if (RegOpenKeyExW(root, name, 0, KEY_READ | KEY_WRITE, &item) == ERROR_SUCCESS) {
            wchar_t path[MAX_PATH]{};
            DWORD size = sizeof(path);
            DWORD type = 0;
            if (RegQueryValueExW(item, L"ExecutablePath", nullptr, &type, reinterpret_cast<BYTE *>(path), &size) == ERROR_SUCCESS && _wcsicmp(path, self) == 0) {
                DWORD promoted = 1;
                RegSetValueExW(item, L"IsPromoted", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&promoted), sizeof(promoted));
            }
            RegCloseKey(item);
        }
        ++index;
        nameLen = 80;
    }
    RegCloseKey(root);
}

void ApplyModeIcon(bool english) {
    if (!g_tray) return;
    if (g_applyingIcon) {
        g_iconPending = true;
        g_iconPendingEnglish = english;
        return;
    }
    g_applyingIcon = true;
    for (;;) {
        g_iconPending = false;
        const bool light = TaskbarUsesLightTheme();
        if (!(g_modeShown && g_modeIcon && g_modeEnglish == english && g_modeLight == light)) {
            HICON icon = MakeModeIcon(english);
            if (icon) {
                NOTIFYICONDATAW data{};
                data.cbSize = sizeof(data);
                data.hWnd = g_tray;
                data.uID = 1;
                data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
                data.uCallbackMessage = WM_TRAY;
                data.hIcon = icon;
                wcscpy_s(data.szTip, english ? L"英，点击切换中文" : L"中，点击切换英文");
                if (!g_modeShown) {
                    g_modeShown = Shell_NotifyIconW(NIM_ADD, &data) == TRUE;
                    if (!g_modeShown) g_modeShown = Shell_NotifyIconW(NIM_MODIFY, &data) == TRUE;
                    if (g_modeShown) SetTimer(g_tray, 7, 600, nullptr);
                } else {
                    Shell_NotifyIconW(NIM_MODIFY, &data);
                }
                if (g_modeIcon && g_modeIcon != icon) DestroyIcon(g_modeIcon);
                g_modeIcon = icon;
                g_modeEnglish = english;
                g_modeLight = light;
            }
        }
        if (!g_iconPending) break;
        english = g_iconPendingEnglish;
    }
    g_applyingIcon = false;
}

void ShowModeIcon(bool english) { ApplyModeIcon(english); }

void HideModeIcon() {
    if (!g_tray || !g_modeShown) return;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = g_tray;
    data.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &data);
    g_modeShown = false;
    g_modePid = 0;
    if (g_modeIcon) DestroyIcon(g_modeIcon);
    g_modeIcon = nullptr;
}

void PinTrDefault() {
    HKEY assembly = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\CTF\\Assemblies\\0x00000804\\{34745C63-B2F0-4784-8B67-5E12C8701A31}", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &assembly, nullptr) != ERROR_SUCCESS) return;
    const wchar_t *clsid = L"{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}";
    const wchar_t *profile = L"{C2A91E70-51D4-4B88-A1E3-66F0D4C8A217}";
    RegSetValueExW(assembly, L"Default", 0, REG_SZ, reinterpret_cast<const BYTE *>(clsid), static_cast<DWORD>((wcslen(clsid) + 1) * sizeof(wchar_t)));
    RegSetValueExW(assembly, L"Profile", 0, REG_SZ, reinterpret_cast<const BYTE *>(profile), static_cast<DWORD>((wcslen(profile) + 1) * sizeof(wchar_t)));
    const DWORD layout = 0x08040804;
    RegSetValueExW(assembly, L"KeyboardLayout", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&layout), sizeof(layout));
    RegCloseKey(assembly);
}

void ActivateTrSession() {
    PinTrDefault();
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return;
    wcscpy_s(slash + 1, static_cast<size_t>(MAX_PATH - (slash + 1 - path)), L"trime-ctl.exe");
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + std::wstring(path) + L"\"";
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) return;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

bool FullscreenGame(HWND hwnd) {
    if (!hwnd) return false;
    wchar_t cls[64]{};
    GetClassNameW(hwnd, cls, 64);
    if (wcscmp(cls, L"POEWindowClass") == 0) return true;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect)) return false;
    HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return false;
    const bool covers = rect.left <= info.rcMonitor.left && rect.top <= info.rcMonitor.top && rect.right >= info.rcMonitor.right && rect.bottom >= info.rcMonitor.bottom;
    return covers && (GetWindowLongW(hwnd, GWL_STYLE) & WS_CAPTION) == 0;
}

void WatchLeaveGame() {
    HWND fg = GetForegroundWindow();
    if (fg) {
        wchar_t cls[32]{};
        GetClassNameW(fg, cls, 32);
        if (wcsncmp(cls, L"TRIME.", 6) == 0) return;
    }
    static HWND last = nullptr;
    static bool lastGame = false;
    if (!fg || fg == last) return;
    const bool game = FullscreenGame(fg);
    if (lastGame && !game) ActivateTrSession();
    last = fg;
    lastGame = game;
}

LRESULT CALLBACK TrayProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (g_taskbarCreated && msg == g_taskbarCreated) {
        if (g_modeShown) {
            g_modeShown = false;
            ApplyModeIcon(g_modeEnglish);
        }
        return 0;
    }
    if (msg == WM_SETTINGCHANGE || msg == WM_THEMECHANGED) {
        if (g_modeShown && TaskbarUsesLightTheme() != g_modeLight) ApplyModeIcon(g_modeEnglish);
    }
    if (msg == WM_TRAY) {
        const UINT event = LOWORD(lParam);
        if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK || event == NIN_SELECT) {
            SendClick("lang");
            return 0;
        }
    }
    if (msg == WM_TIMER && wParam == 7) {
        KillTimer(hwnd, 7);
        PromoteModeIcon();
        return 0;
    }
    if (msg == WM_TIMER && wParam == 9) {
        WatchLeaveGame();
        static int pruneTick = 0;
        if (++pruneTick >= 15) {
            pruneTick = 0;
            PruneDeadModePids();
            SyncModeIcon();
        }
        return 0;
    }
    if (msg == WM_ENDSESSION || msg == WM_CLOSE) {
        HideEmojiPanel();
        if (g_modeShown) HideModeIcon();
        ReleaseModeCache();
        if (msg == WM_CLOSE) DestroyWindow(hwnd);
        return 0;
    }
    if (msg == WM_DESTROY && g_modeShown) HideModeIcon();
    if (msg == WM_DESTROY) ReleaseModeCache();
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::string Field(const std::string &json, const char *name) {
    const std::string key = std::string("\"") + name + "\"";
    size_t at = 0;
    while ((at = json.find(key, at)) != std::string::npos) {
        const size_t colon = json.find(':', at + key.size());
        bool gap = colon != std::string::npos;
        for (size_t i = at + key.size(); gap && i < colon; ++i) {
            if (json[i] != ' ') gap = false;
        }
        const char before = at == 0 ? '{' : json[at - 1];
        if (gap && (before == '{' || before == ',' || before == ' ')) {
            at = colon;
            break;
        }
        at += key.size();
        if (at >= json.size()) return {};
    }
    if (at >= json.size() || json[at] != ':') return {};
    ++at;
    while (at < json.size() && json[at] == ' ') ++at;
    if (at < json.size() && json[at] == '"') {
        std::string out;
        for (size_t i = at + 1; i < json.size() && json[i] != '"'; ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) out.push_back(json[++i]);
            else out.push_back(json[i]);
        }
        return out;
    }
    size_t end = at;
    while (end < json.size() && json[end] != ',' && json[end] != '}') ++end;
    return json.substr(at, end - at);
}

std::vector<std::wstring> Items(const std::string &json) {
    std::vector<std::wstring> out;
    const size_t at = json.find("\"items\"");
    if (at == std::string::npos) return out;
    size_t i = json.find('[', at);
    if (i == std::string::npos) return out;
    ++i;
    while (i < json.size() && json[i] != ']') {
        if (json[i] == '"') {
            std::string word;
            for (++i; i < json.size() && json[i] != '"'; ++i) {
                if (json[i] == '\\' && i + 1 < json.size()) word.push_back(json[++i]);
                else word.push_back(json[i]);
            }
            out.push_back(FromUtf8(word));
        }
        ++i;
    }
    return out;
}

void PaintRound(HDC dc, RECT rect, int radius, COLORREF color) {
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

BOOL CALLBACK HideLegacyCandidate(HWND hwnd, LPARAM) {
    wchar_t cls[64]{};
    if (!GetClassNameW(hwnd, cls, 64) || wcscmp(cls, L"TRIME.Candidates") != 0) return TRUE;
    RECT rect{};
    GetWindowRect(hwnd, &rect);
    if (IsWindowVisible(hwnd) || rect.left > -10000) {
        SetWindowPos(hwnd, nullptr, -32000, -32000, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    }
    return TRUE;
}

void HideLegacyBars() {
    EnumWindows(HideLegacyCandidate, 0);
}

bool FlagLetters(const std::wstring &word, wchar_t &first, wchar_t &second) {
    int codes[2]{};
    int count = 0;
    for (size_t i = 0; i < word.size() && count < 2; ) {
        unsigned int code = word[i];
        if (code >= 0xD800 && code <= 0xDBFF && i + 1 < word.size()) {
            code = 0x10000 + ((code - 0xD800) << 10) + (word[i + 1] - 0xDC00);
            i += 2;
        } else {
            i += 1;
        }
        codes[count++] = static_cast<int>(code);
    }
    if (count != 2 || codes[0] < 0x1F1E6 || codes[0] > 0x1F1FF || codes[1] < 0x1F1E6 || codes[1] > 0x1F1FF) return false;
    first = static_cast<wchar_t>(L'A' + codes[0] - 0x1F1E6);
    second = static_cast<wchar_t>(L'A' + codes[1] - 0x1F1E6);
    return true;
}

void FillSolid(HDC dc, RECT rect, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void FillBands(HDC dc, RECT rect, const COLORREF *colors, int count, bool vertical) {
    const int span = vertical ? rect.right - rect.left : rect.bottom - rect.top;
    for (int i = 0; i < count; ++i) {
        RECT part = rect;
        if (vertical) {
            part.left = rect.left + span * i / count;
            part.right = rect.left + span * (i + 1) / count;
        } else {
            part.top = rect.top + span * i / count;
            part.bottom = rect.top + span * (i + 1) / count;
        }
        FillSolid(dc, part, colors[i]);
    }
}

void FillCircle(HDC dc, int cx, int cy, int radius, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Ellipse(dc, cx - radius, cy - radius, cx + radius, cy + radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void FillCross(HDC dc, RECT rect, COLORREF ground, COLORREF cross, bool nordic) {
    FillSolid(dc, rect, ground);
    const int w = rect.right - rect.left;
    const int h = rect.bottom - rect.top;
    const int bar = h / 5;
    const int cx = nordic ? rect.left + w * 2 / 5 : (rect.left + rect.right) / 2;
    RECT vertical{cx - bar / 2, rect.top, cx + bar / 2, rect.bottom};
    RECT horizontal{rect.left, rect.top + h / 2 - bar / 2, rect.right, rect.top + h / 2 + bar / 2};
    FillSolid(dc, vertical, cross);
    FillSolid(dc, horizontal, cross);
}

std::wstring ExeDir() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t *slash = wcsrchr(path, L'\\');
    if (slash) *slash = 0;
    return path;
}

HBITMAP LoadPng(const std::wstring &file, int &width, int &height) {
    static IWICImagingFactory *wic = nullptr;
    if (!wic) {
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    }
    if (!wic) return nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    if (FAILED(wic->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) || !decoder) return nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *convert = nullptr;
    decoder->GetFrame(0, &frame);
    wic->CreateFormatConverter(&convert);
    HBITMAP bitmap = nullptr;
    if (frame && convert && SUCCEEDED(convert->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))) {
        UINT w = 0;
        UINT h = 0;
        convert->GetSize(&w, &h);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = static_cast<LONG>(w);
        info.bmiHeader.biHeight = -static_cast<LONG>(h);
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void *bits = nullptr;
        HDC screen = GetDC(nullptr);
        bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        ReleaseDC(nullptr, screen);
        if (bitmap && bits && SUCCEEDED(convert->CopyPixels(nullptr, w * 4, w * h * 4, static_cast<BYTE *>(bits)))) {
            width = static_cast<int>(w);
            height = static_cast<int>(h);
        } else {
            if (bitmap) DeleteObject(bitmap);
            bitmap = nullptr;
        }
    }
    if (convert) convert->Release();
    if (frame) frame->Release();
    decoder->Release();
    return bitmap;
}

bool DrawFlagImage(HDC dc, RECT box, wchar_t first, wchar_t second) {
    wchar_t name[40]{};
    swprintf_s(name, L"%x-%x.png", 0x1F1E6 + (first - L'A'), 0x1F1E6 + (second - L'A'));
    static std::vector<std::wstring> keys;
    static std::vector<HBITMAP> images;
    static std::vector<int> widths;
    static std::vector<int> heights;
    const std::wstring key = name;
    int found = -1;
    for (int i = 0; i < static_cast<int>(keys.size()); ++i) {
        if (keys[i] == key) {
            found = i;
            break;
        }
    }
    if (found < 0) {
        int width = 0;
        int height = 0;
        HBITMAP image = LoadPng(ExeDir() + L"\\emoji\\" + key, width, height);
        keys.push_back(key);
        images.push_back(image);
        widths.push_back(width);
        heights.push_back(height);
        found = static_cast<int>(keys.size()) - 1;
    }
    if (!images[found]) return false;
    const int boxW = box.right - box.left;
    const int boxH = box.bottom - box.top;
    int side = boxH - 2;
    if (side > boxW - 2) side = boxW - 2;
    if (side < 8) return false;
    const int left = box.left + (boxW - side) / 2;
    const int top = box.top + (boxH - side) / 2;
    HDC mem = CreateCompatibleDC(dc);
    HGDIOBJ old = SelectObject(mem, images[found]);
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(dc, left, top, side, side, mem, 0, 0, widths[found], heights[found], blend);
    SelectObject(mem, old);
    DeleteDC(mem);
    return true;
}

bool DrawCountryFlag(HDC dc, RECT box, wchar_t first, wchar_t second) {
    if (DrawFlagImage(dc, box, first, second)) return true;
    RECT rect = box;
    InflateRect(&rect, -1, -2);
    if (rect.right - rect.left < 8 || rect.bottom - rect.top < 8) return false;
    const int key = (first << 8) | second;
    const COLORREF red = RGB(198, 12, 48);
    const COLORREF white = RGB(255, 255, 255);
    const COLORREF blue = RGB(0, 82, 165);
    auto bands = [&](bool vertical, COLORREF a, COLORREF b, COLORREF c, int n) {
        COLORREF colors[5] = {a, b, c, a, b};
        if (n == 2) colors[1] = b;
        if (n == 5) { colors[0] = a; colors[1] = b; colors[2] = c; colors[3] = b; colors[4] = a; }
        FillBands(dc, rect, colors, n, vertical);
    };
    switch (key) {
    case ('C' << 8) | 'N': {
        FillSolid(dc, rect, RGB(222, 41, 16));
        FillCircle(dc, rect.left + (rect.right - rect.left) / 3, rect.top + (rect.bottom - rect.top) / 3, (rect.bottom - rect.top) / 7, RGB(255, 222, 0));
        break;
    }
    case ('U' << 8) | 'S': {
        COLORREF stripes[7] = {RGB(178, 34, 52), white, RGB(178, 34, 52), white, RGB(178, 34, 52), white, RGB(178, 34, 52)};
        FillBands(dc, rect, stripes, 7, false);
        RECT canton{rect.left, rect.top, rect.left + (rect.right - rect.left) * 2 / 5, rect.top + (rect.bottom - rect.top) * 4 / 7};
        FillSolid(dc, canton, RGB(10, 49, 97));
        break;
    }
    case ('J' << 8) | 'P':
        FillSolid(dc, rect, white);
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 4, RGB(188, 0, 45));
        break;
    case ('K' << 8) | 'R':
        FillSolid(dc, rect, white);
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 5, RGB(205, 46, 58));
        break;
    case ('K' << 8) | 'P':
        bands(false, RGB(2, 79, 162), white, RGB(237, 28, 39), 5);
        break;
    case ('G' << 8) | 'B':
        FillCross(dc, rect, RGB(1, 33, 105), RGB(200, 16, 46), false);
        break;
    case ('F' << 8) | 'R': bands(true, RGB(0, 85, 164), white, RGB(239, 65, 53), 3); break;
    case ('D' << 8) | 'E': bands(false, RGB(0, 0, 0), RGB(221, 0, 0), RGB(255, 206, 0), 3); break;
    case ('I' << 8) | 'T': bands(true, RGB(0, 146, 70), white, RGB(206, 43, 55), 3); break;
    case ('E' << 8) | 'S': bands(false, RGB(170, 21, 27), RGB(241, 191, 0), RGB(170, 21, 27), 3); break;
    case ('R' << 8) | 'U': bands(false, white, RGB(0, 57, 166), RGB(213, 43, 30), 3); break;
    case ('C' << 8) | 'A': bands(true, red, white, red, 3); break;
    case ('A' << 8) | 'U':
        FillSolid(dc, rect, RGB(0, 0, 139));
        FillCircle(dc, rect.left + (rect.right - rect.left) / 4, rect.top + (rect.bottom - rect.top) / 3, (rect.bottom - rect.top) / 8, white);
        break;
    case ('N' << 8) | 'Z':
        FillSolid(dc, rect, RGB(0, 36, 125));
        FillCircle(dc, rect.right - (rect.right - rect.left) / 4, rect.bottom - (rect.bottom - rect.top) / 3, (rect.bottom - rect.top) / 8, white);
        break;
    case ('B' << 8) | 'R':
        FillSolid(dc, rect, RGB(0, 156, 59));
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 4, RGB(255, 223, 0));
        break;
    case ('A' << 8) | 'R': bands(false, RGB(116, 172, 223), white, RGB(116, 172, 223), 3); break;
    case ('M' << 8) | 'X': bands(true, RGB(0, 104, 71), white, RGB(206, 17, 38), 3); break;
    case ('I' << 8) | 'N': bands(false, RGB(255, 153, 51), white, RGB(19, 136, 8), 3); break;
    case ('T' << 8) | 'H': bands(false, RGB(165, 25, 49), white, RGB(45, 42, 74), 5); break;
    case ('V' << 8) | 'N':
        FillSolid(dc, rect, RGB(218, 37, 29));
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 6, RGB(255, 255, 0));
        break;
    case ('S' << 8) | 'G': bands(false, RGB(239, 51, 64), white, white, 2); break;
    case ('M' << 8) | 'Y': bands(false, RGB(204, 0, 0), white, RGB(204, 0, 0), 5); break;
    case ('I' << 8) | 'D': bands(false, RGB(206, 17, 38), white, white, 2); break;
    case ('P' << 8) | 'H': bands(false, RGB(0, 56, 168), RGB(206, 17, 38), RGB(206, 17, 38), 2); break;
    case ('M' << 8) | 'M': bands(false, RGB(254, 203, 0), RGB(52, 178, 51), RGB(234, 40, 57), 3); break;
    case ('K' << 8) | 'H': bands(false, RGB(3, 46, 161), RGB(227, 24, 55), RGB(3, 46, 161), 3); break;
    case ('L' << 8) | 'A':
        bands(false, RGB(206, 17, 38), RGB(0, 40, 104), RGB(206, 17, 38), 3);
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 7, white);
        break;
    case ('M' << 8) | 'N': bands(true, RGB(196, 30, 58), RGB(0, 102, 179), RGB(196, 30, 58), 3); break;
    case ('T' << 8) | 'R':
        FillSolid(dc, rect, RGB(227, 10, 23));
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 5, white);
        break;
    case ('S' << 8) | 'A': FillSolid(dc, rect, RGB(0, 108, 53)); break;
    case ('A' << 8) | 'E': bands(false, RGB(0, 115, 47), white, RGB(0, 0, 0), 3); break;
    case ('E' << 8) | 'G': bands(false, RGB(206, 17, 38), white, RGB(0, 0, 0), 3); break;
    case ('Z' << 8) | 'A': bands(false, RGB(222, 56, 49), white, RGB(0, 119, 73), 3); break;
    case ('C' << 8) | 'H':
        FillSolid(dc, rect, RGB(218, 41, 28));
        FillCross(dc, rect, RGB(218, 41, 28), white, false);
        break;
    case ('S' << 8) | 'E': FillCross(dc, rect, RGB(0, 106, 167), RGB(254, 204, 0), true); break;
    case ('N' << 8) | 'O': FillCross(dc, rect, RGB(186, 12, 47), RGB(0, 32, 91), true); break;
    case ('D' << 8) | 'K': FillCross(dc, rect, RGB(198, 12, 48), white, true); break;
    case ('F' << 8) | 'I': FillCross(dc, rect, white, RGB(0, 47, 108), true); break;
    case ('N' << 8) | 'L': bands(false, RGB(174, 28, 40), white, RGB(33, 70, 139), 3); break;
    case ('B' << 8) | 'E': bands(true, RGB(0, 0, 0), RGB(255, 233, 54), RGB(255, 15, 33), 3); break;
    case ('A' << 8) | 'T': bands(false, RGB(237, 41, 57), white, RGB(237, 41, 57), 3); break;
    case ('P' << 8) | 'L': bands(false, white, RGB(220, 20, 60), RGB(220, 20, 60), 2); break;
    case ('U' << 8) | 'A': bands(false, RGB(0, 91, 187), RGB(255, 213, 0), RGB(255, 213, 0), 2); break;
    case ('G' << 8) | 'R': bands(false, RGB(13, 94, 175), white, RGB(13, 94, 175), 5); break;
    case ('P' << 8) | 'T': bands(true, RGB(0, 102, 0), RGB(255, 0, 0), RGB(255, 0, 0), 2); break;
    case ('I' << 8) | 'E': bands(true, RGB(22, 155, 98), white, RGB(255, 136, 62), 3); break;
    case ('P' << 8) | 'K': bands(true, white, RGB(1, 65, 28), RGB(1, 65, 28), 2); break;
    case ('I' << 8) | 'R': bands(false, RGB(35, 159, 64), white, RGB(218, 0, 0), 3); break;
    case ('I' << 8) | 'Q': bands(false, RGB(206, 17, 38), white, RGB(0, 0, 0), 3); break;
    case ('I' << 8) | 'L': bands(false, white, RGB(0, 56, 184), white, 3); break;
    case ('C' << 8) | 'U':
        bands(false, RGB(0, 42, 143), white, RGB(0, 42, 143), 5);
        {
            RECT hoist{rect.left, rect.top, rect.left + (rect.right - rect.left) / 3, rect.bottom};
            FillSolid(dc, hoist, RGB(207, 20, 43));
        }
        break;
    case ('C' << 8) | 'L':
        bands(false, white, RGB(213, 43, 30), RGB(213, 43, 30), 2);
        {
            RECT canton{rect.left, rect.top, rect.left + (rect.right - rect.left) / 3, rect.top + (rect.bottom - rect.top) / 2};
            FillSolid(dc, canton, RGB(0, 57, 166));
        }
        break;
    case ('P' << 8) | 'E': bands(true, RGB(217, 16, 35), white, RGB(217, 16, 35), 3); break;
    case ('C' << 8) | 'O': bands(false, RGB(255, 205, 0), RGB(0, 48, 135), RGB(200, 16, 46), 3); break;
    case ('C' << 8) | 'Z': bands(false, white, RGB(215, 20, 26), RGB(215, 20, 26), 2); break;
    case ('H' << 8) | 'U': bands(false, RGB(206, 17, 38), white, RGB(67, 111, 77), 3); break;
    case ('H' << 8) | 'K':
        FillSolid(dc, rect, RGB(222, 41, 16));
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 6, white);
        break;
    case ('M' << 8) | 'O':
        FillSolid(dc, rect, RGB(0, 122, 83));
        FillCircle(dc, (rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2, (rect.bottom - rect.top) / 6, RGB(255, 215, 0));
        break;
    case ('T' << 8) | 'W':
        FillSolid(dc, rect, RGB(254, 0, 0));
        {
            RECT canton{rect.left, rect.top, rect.left + (rect.right - rect.left) * 2 / 5, rect.top + (rect.bottom - rect.top) / 2};
            FillSolid(dc, canton, RGB(0, 0, 149));
            FillCircle(dc, (canton.left + canton.right) / 2, (canton.top + canton.bottom) / 2, (canton.bottom - canton.top) / 5, white);
        }
        break;
    default:
        FillSolid(dc, rect, RGB(230, 236, 240));
        break;
    }
    HBRUSH edge = CreateSolidBrush(RGB(176, 184, 192));
    FrameRect(dc, &rect, edge);
    DeleteObject(edge);
    return true;
}

void DrawColorGlyph(HDC dc, RECT box, const wchar_t *text, float size);
bool EmojiWord(const std::wstring &word);

void DrawCandidateWord(HDC dc, RECT box, const std::wstring &word) {
    wchar_t first = 0;
    wchar_t second = 0;
    if (FlagLetters(word, first, second)) {
        DrawCountryFlag(dc, box, first, second);
        return;
    }
    if (EmojiWord(word)) {
        const float size = static_cast<float>((box.bottom - box.top) * 3 / 4);
        DrawColorGlyph(dc, box, word.c_str(), size > 8.f ? size : 8.f);
        return;
    }
    DrawTextW(dc, word.c_str(), -1, &box, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

bool EmojiWord(const std::wstring &word) {
    for (wchar_t ch : word) {
        if (ch >= 0x2600 && ch <= 0x27BF) return true;
        if (ch >= 0xD800 && ch <= 0xDBFF) return true;
        if (ch == 0x2764 || ch == 0xFE0F) return true;
    }
    return false;
}

int Px(int value) {
    return MulDiv(value, g_dpi, 96);
}


int FixedBarWidth() {
    int width = MulDiv(857, g_dpi < 96 ? 96 : g_dpi, 144);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int limit = (work.right - work.left) - Px(16);
    if (limit > Px(280) && width > limit) width = limit;
    return width;
}

void UpdateDpi(int x, int y);

int LogicalForHeight(int logicalHeight) {
    if (logicalHeight >= 2000) return 20;
    if (logicalHeight >= 1300) return 18;
    if (logicalHeight >= 1000) return 17;
    return 16;
}

int FontDevicePx() {
    UpdateDpi(g_x, g_y);
    if (!g_autoFont) {
        int px = Px(g_font);
        if (px < Px(18)) px = Px(18);
        if (px > 48) px = 48;
        return px;
    }
    POINT point{g_x, g_y};
    HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    int pixels = GetSystemMetrics(SM_CYSCREEN);
    if (GetMonitorInfoW(monitor, &info)) pixels = info.rcMonitor.bottom - info.rcMonitor.top;
    const int dpi = g_dpi < 96 ? 96 : g_dpi;
    const int logical = LogicalForHeight(MulDiv(pixels, 96, dpi));
    int px = MulDiv(logical, dpi, 96);
    if (px < Px(18)) px = Px(18);
    if (px > 48) px = 48;
    return px;
}

HFONT MakeSharpFont(int px, const wchar_t *face) {
    return CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_NATURAL_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
}

void UpdateDpi(int x, int y) {
    if (!g_aware) {
        g_dpi = 96;
        return;
    }
    POINT point{x, y};
    HMONITOR monitor = MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST);
    using GetDpi = HRESULT (WINAPI *)(HMONITOR, int, UINT *, UINT *);
    static HMODULE shcore = LoadLibraryW(L"shcore.dll");
    static GetDpi getDpi = shcore ? reinterpret_cast<GetDpi>(GetProcAddress(shcore, "GetDpiForMonitor")) : nullptr;
    UINT dx = 96;
    UINT dy = 96;
    if (getDpi && monitor && SUCCEEDED(getDpi(monitor, 0, &dx, &dy)) && dx >= 96 && dx <= 480) g_dpi = static_cast<int>(dx);
}

void DrawColorGlyph(HDC dc, RECT box, const wchar_t *text, float size) {
    const int width = box.right - box.left;
    const int height = box.bottom - box.top;
    if (!text || !text[0] || width < 2 || height < 2) return;
    struct CachedGlyph {
        std::wstring text;
        int w = 0;
        int h = 0;
        int sizePx = 0;
        HBITMAP dib = nullptr;
    };
    static std::vector<CachedGlyph> cache;
    const int sizePx = static_cast<int>(size);
    for (const CachedGlyph &item : cache) {
        if (item.w != width || item.h != height || item.sizePx != sizePx || item.text != text || !item.dib) continue;
        HDC mem = CreateCompatibleDC(dc);
        if (!mem) return;
        HGDIOBJ old = SelectObject(mem, item.dib);
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        AlphaBlend(dc, box.left, box.top, width, height, mem, 0, 0, width, height, blend);
        SelectObject(mem, old);
        DeleteDC(mem);
        return;
    }
    static ID2D1Factory *factory = nullptr;
    static IDWriteFactory *writer = nullptr;
    static IWICImagingFactory *wic = nullptr;
    static bool ready = false;
    if (!ready) {
        ready = true;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory);
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&writer));
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    }
    if (!factory || !writer || !wic) return;
    IWICBitmap *bitmap = nullptr;
    if (FAILED(wic->CreateBitmap(static_cast<UINT>(width), static_cast<UINT>(height), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, &bitmap)) || !bitmap) return;
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    ID2D1RenderTarget *target = nullptr;
    if (FAILED(factory->CreateWicBitmapRenderTarget(bitmap, &props, &target)) || !target) {
        bitmap->Release();
        return;
    }
    IDWriteTextFormat *format = nullptr;
    writer->CreateTextFormat(L"Segoe UI Emoji", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-US", &format);
    if (!format) {
        target->Release();
        bitmap->Release();
        return;
    }
    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    ID2D1SolidColorBrush *brush = nullptr;
    target->CreateSolidColorBrush(D2D1::ColorF(0.f, 0.f, 0.f, 1.f), &brush);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
    target->DrawText(text, static_cast<UINT32>(wcslen(text)), format, D2D1::RectF(0, 0, static_cast<float>(width), static_cast<float>(height)), brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    const HRESULT drawn = target->EndDraw();
    if (SUCCEEDED(drawn)) {
        IWICBitmapLock *lock = nullptr;
        WICRect area{0, 0, width, height};
        UINT stride = 0;
        UINT byteCount = 0;
        BYTE *src = nullptr;
        if (SUCCEEDED(bitmap->Lock(&area, WICBitmapLockRead, &lock)) && lock && SUCCEEDED(lock->GetStride(&stride)) && SUCCEEDED(lock->GetDataPointer(&byteCount, &src)) && src) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP dib = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (mem && dib && bits) {
                auto *dst = static_cast<BYTE *>(bits);
                for (int y = 0; y < height; ++y) memcpy(dst + static_cast<size_t>(y) * width * 4, src + static_cast<size_t>(y) * stride, static_cast<size_t>(width) * 4);
                if (cache.size() >= 240) {
                    DeleteObject(cache.front().dib);
                    cache.erase(cache.begin());
                }
                CachedGlyph kept;
                kept.text = text;
                kept.w = width;
                kept.h = height;
                kept.sizePx = sizePx;
                kept.dib = dib;
                cache.push_back(std::move(kept));
                dib = nullptr;
                HGDIOBJ old = SelectObject(mem, cache.back().dib);
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                AlphaBlend(dc, box.left, box.top, width, height, mem, 0, 0, width, height, blend);
                SelectObject(mem, old);
            }
            if (dib) DeleteObject(dib);
            if (mem) DeleteDC(mem);
        }
        if (lock) lock->Release();
    }
    if (brush) brush->Release();
    format->Release();
    target->Release();
    bitmap->Release();
}

struct GridMetrics {
    int cols = 9;
    int rows = 1;
    int colW = 0;
    int rowH = 0;
    int numberW = 0;
    int pad = 0;
    int gap = 0;
    int toolW = 0;
    int count = 0;
};

GridMetrics MeasureGrid(HDC dc) {
    GridMetrics grid;
    grid.pad = Px(8);
    grid.gap = Px(8);
    grid.toolW = Px(34) * 2 + Px(8);
    grid.count = static_cast<int>(g_items.size());
    if (grid.count > 36) grid.count = 36;
    SIZE numberSize{};
    GetTextExtentPoint32W(dc, L"9", 1, &numberSize);
    grid.numberW = numberSize.cx;
    TEXTMETRIC metrics{};
    GetTextMetricsW(dc, &metrics);
    grid.rowH = metrics.tmHeight + Px(10);
    int maxWord = 0;
    for (int i = 0; i < grid.count; ++i) {
        SIZE wordSize{};
        GetTextExtentPoint32W(dc, g_items[i].c_str(), static_cast<int>(g_items[i].size()), &wordSize);
        if (wordSize.cx > maxWord) maxWord = wordSize.cx;
    }
    const int minCell = grid.numberW + grid.gap + maxWord + Px(16);
    const int inner = FixedBarWidth() - grid.pad * 2 - grid.toolW;
    grid.cols = 6;
    grid.colW = inner / grid.cols;
    if (grid.colW < Px(48)) grid.colW = Px(48);
    grid.rows = grid.count > 0 ? (grid.count + grid.cols - 1) / grid.cols : 1;
    return grid;
}

int ToolWidth() {
    return Px(22) + Px(26) + Px(14);
}

void DrawTools(HDC dc, int x, int height) {
    const int downW = Px(22);
    const int faceW = Px(26);
    const int top = Px(2);
    const int bottom = height - Px(2);
    g_up = RECT{};
    g_down = RECT{x, top, x + downW, bottom};
    g_face = RECT{x + downW, top, x + downW + faceW, bottom};
    const int cx = (g_down.left + g_down.right) / 2;
    const int cy = (g_down.top + g_down.bottom) / 2 + Px(1);
    const int arm = Px(5);
    const int rise = Px(3);
    LOGBRUSH brush{BS_SOLID, RGB(150, 158, 154), 0};
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_ENDCAP_ROUND | PS_JOIN_ROUND, Px(2) > 2 ? Px(2) : 2, &brush, 0, nullptr);
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, cx - arm, cy - rise, nullptr);
    LineTo(dc, cx, cy + rise);
    LineTo(dc, cx + arm, cy - rise);
    SelectObject(dc, old);
    DeleteObject(pen);
    DrawColorGlyph(dc, g_face, L"😀", static_cast<float>(Px(18)));
}

int ActiveFlowRow() {
    int count = 0;
    for (int row = 0; row < static_cast<int>(g_spans.size()); ++row) {
        if (g_cursor < count + g_spans[row]) return row;
        count += g_spans[row];
    }
    return 0;
}

struct FlowMetrics {
    int width = 0;
    int height = 0;
};

int CandidateWidth(HDC dc, HFONT font, HFONT emojiFont, const std::wstring &word, int fontPx) {
    SelectObject(dc, EmojiWord(word) ? emojiFont : font);
    if (EmojiWord(word)) return fontPx + Px(8);
    SIZE wordSize{};
    GetTextExtentPoint32W(dc, word.c_str(), static_cast<int>(word.size()), &wordSize);
    return wordSize.cx;
}

void PackSpansIfNeeded(HDC dc, HFONT font) {
    if (!g_spans.empty() || g_items.size() <= 9) return;
    SelectObject(dc, font);
    SIZE numberSize{};
    GetTextExtentPoint32W(dc, L"6", 1, &numberSize);
    const int gutter = numberSize.cx + Px(14);
    const int gap = Px(18);
    const int limit = FixedBarWidth() - Px(28);
    int used = 0;
    int count = 0;
    int rows = 0;
    const int total = static_cast<int>(g_items.size());
    for (int i = 0; i < total && rows < 5; ++i) {
        const int need = gutter + CandidateWidth(dc, font, font, g_items[i], FontDevicePx()) + gap;
        if (count > 0 && (count >= 6 || used + need > limit)) {
            g_spans.push_back(count);
            rows += 1;
            count = 0;
            used = 0;
            if (rows >= 5) break;
        }
        count += 1;
        used += need;
    }
    if (count > 0 && rows < 5) g_spans.push_back(count);
}

FlowMetrics LayoutFlow(HDC dc, bool draw, HFONT font, HFONT emojiFont) {
    const int padX = Px(14);
    const int padY = Px(8);
    const int fontPx = FontDevicePx();
    const int panelH = MulDiv(308, g_dpi < 96 ? 96 : g_dpi, 144);
    const int rowH = (panelH - padY * 2) / 5;
    const int scrollW = g_barPages > 1 ? Px(18) : 0;
    const int baseWidth = FixedBarWidth();
    SelectObject(dc, font);
    SIZE numberSize{};
    GetTextExtentPoint32W(dc, L"6", 1, &numberSize);
    const int gutter = numberSize.cx + Px(6);
    const int active = ActiveFlowRow();
    const COLORREF wordInk = RGB(38, 38, 38);
    int index = 0;
    const int panelWidth = baseWidth;
    if (draw) {
        g_hits.clear();
        g_scroll = RECT{};
    }
    for (int row = 0; row < static_cast<int>(g_spans.size()); ++row) {
        const int top = padY + row * rowH;
        const int cols = g_spans[row] > 0 ? g_spans[row] : 1;
        const int inner = panelWidth - scrollW - padX * 2;
        const int colW = inner / cols;
        int x = padX;
        for (int col = 0; col < g_spans[row] && index < static_cast<int>(g_items.size()); ++col, ++index) {
            const int wordWidth = CandidateWidth(dc, font, emojiFont, g_items[index], fontPx);
            const int textTop = top + Px(3);
            const int textBottom = top + rowH - Px(3);
            const int wordX = x + Px(6) + gutter;
            const int itemRight = x + colW;
            RECT cell{x, top, itemRight, top + rowH};
            const bool selected = index == g_cursor;
            if (draw) {
                if (selected) {
                    RECT pill{x + Px(4), textTop, wordX + wordWidth + Px(8), textBottom};
                    const int radius = (pill.bottom - pill.top) / 2;
                    PaintRound(dc, pill, radius > 0 ? radius : Px(8), kGreen);
                }
                SetTextColor(dc, selected ? RGB(255, 255, 255) : (row == active ? kGreen : RGB(46, 140, 86)));
                RECT numberRect{x + Px(8), textTop, x + Px(8) + numberSize.cx, textBottom};
                std::wstring number = std::to_wstring(col + 1);
                DrawTextW(dc, number.c_str(), -1, &numberRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                SetTextColor(dc, selected ? RGB(255, 255, 255) : wordInk);
                const int wordLimit = itemRight - Px(4);
                RECT wordRect{wordX, textTop, wordX + wordWidth + Px(4) < wordLimit ? wordX + wordWidth + Px(4) : wordLimit, textBottom};
                DrawCandidateWord(dc, wordRect, g_items[index]);
                g_hits.push_back(cell);
            }
            x = itemRight;
        }
    }
    const int rowsShown = 5;
    const int width = panelWidth;
    if (draw) {
        HPEN line = CreatePen(PS_SOLID, 1, RGB(226, 228, 227));
        HGDIOBJ oldLine = SelectObject(dc, line);
        for (int row = 1; row < rowsShown; ++row) {
            const int yLine = padY + row * rowH;
            MoveToEx(dc, padX, yLine, nullptr);
            LineTo(dc, panelWidth - scrollW - Px(8), yLine);
        }
        SelectObject(dc, oldLine);
        DeleteObject(line);
    }
    if (draw && g_barPages > 1) {
        const int trackTop = padY + Px(6);
        const int trackBottom = padY + rowsShown * rowH - Px(6);
        const int trackLeft = width - Px(14);
        RECT track{trackLeft, trackTop, trackLeft + Px(6), trackBottom > trackTop + Px(24) ? trackBottom : trackTop + Px(24)};
        PaintRound(dc, track, Px(3), RGB(232, 234, 233));
        const int span = track.bottom - track.top;
        int thumb = span / g_barPages;
        if (thumb < Px(22)) thumb = Px(22);
        if (thumb > span) thumb = span;
        const int travel = span - thumb;
        const int thumbTop = track.top + (g_barPages > 1 ? travel * g_barPage / (g_barPages - 1) : 0);
        RECT thumbRect{track.left, thumbTop, track.right, thumbTop + thumb};
        PaintRound(dc, thumbRect, Px(3), RGB(120, 128, 124));
        g_scroll = RECT{track.left - Px(8), track.top, width - Px(2), track.bottom};
    }
    FlowMetrics metrics;
    metrics.width = width;
    metrics.height = padY * 2 + rowsShown * rowH;
    if (metrics.height < Px(48)) metrics.height = Px(48);
    return metrics;
}

bool SingleGlyphRow(int count) {
    if (count < 2) return false;
    for (int i = 0; i < count; ++i) {
        int glyphs = 0;
        const std::wstring &word = g_items[static_cast<size_t>(i)];
        for (size_t n = 0; n < word.size(); ++n) {
            if (word[n] >= 0xD800 && word[n] <= 0xDBFF) ++n;
            glyphs += 1;
        }
        if (glyphs != 1) return false;
    }
    return true;
}

int ChipNatural(HDC dc, HFONT font, int fontPx, int index, int numberGap = -1) {
    SelectObject(dc, font);
    std::wstring number = std::to_wstring(index + 1);
    SIZE numberSize{};
    SIZE wordSize{};
    GetTextExtentPoint32W(dc, number.c_str(), static_cast<int>(number.size()), &numberSize);
    if (numberGap < 0) numberGap = Px(2);
    if (EmojiWord(g_items[index])) wordSize.cx = fontPx + Px(8);
    else GetTextExtentPoint32W(dc, g_items[index].c_str(), static_cast<int>(g_items[index].size()), &wordSize);
    return Px(4) + numberSize.cx + numberGap + wordSize.cx + Px(4);
}

struct SingleRowPlan {
    int count = 0;
    int cell = 0;
    int left = 0;
};

SingleRowPlan PlanSingleRow(HDC dc, HFONT font, int fontPx, int barWidth) {
    const int left = Px(8);
    const int gap = Px(4);
    int budget = barWidth - ToolWidth() - left - Px(28);
    if (budget < Px(48)) budget = Px(48);
    int available = static_cast<int>(g_items.size());
    if (available > 6) available = 6;
    SingleRowPlan plan;
    plan.left = left;
    int used = 0;
    int count = 0;
    for (int i = 0; i < available; ++i) {
        const int natural = ChipNatural(dc, font, fontPx, i);
        const int need = natural + (count ? gap : 0);
        if (count > 0 && used + need > budget) break;
        used += need;
        count += 1;
    }
    plan.count = count;
    plan.cell = 0;
    return plan;
}

int SingleRowWidth(HDC dc, HFONT font, int fontPx) {
    (void)dc;
    (void)font;
    (void)fontPx;
    return FixedBarWidth();
}

void PaintBar(HDC dc, int width, int height) {
    const int fontPx = FontDevicePx();
    HFONT font = MakeSharpFont(fontPx, L"Microsoft YaHei");
    HFONT emojiFont = MakeSharpFont(fontPx, L"Segoe UI Emoji");
    RECT all{0, 0, width, height};
    HBRUSH background = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &all, background);
    DeleteObject(background);
    const int pad = Px(3);
    const int toolW = ToolWidth();
    const bool grid = g_items.size() > 9;
    SetBkMode(dc, TRANSPARENT);
    g_hits.clear();
    g_up = g_down = g_face = RECT{};
    SelectObject(dc, font);
    if (!g_spans.empty()) {
        HPEN border = CreatePen(PS_SOLID, 1, RGB(228, 230, 229));
        HGDIOBJ oldPen = SelectObject(dc, border);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, 0, 0, width - 1, height - 1, Px(16), Px(16));
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(border);
        LayoutFlow(dc, true, font, emojiFont);
    } else if (grid) {
        const GridMetrics layout = MeasureGrid(dc);
        for (int i = 0; i < layout.count; ++i) {
            const int col = i % layout.cols;
            const int row = i / layout.cols;
            const int left = layout.pad + col * layout.colW;
            const int top = layout.pad + row * layout.rowH;
            RECT chip{left, top, left + layout.colW - layout.gap / 2, top + layout.rowH - Px(2)};
            const int textTop = top;
            const int textBottom = top + layout.rowH - Px(2);
            const int wordLeft = left + Px(8) + layout.numberW + layout.gap;
            const bool numbered = row == (layout.cols > 0 ? g_cursor / layout.cols : 0);
            const bool selected = i == g_cursor;
            SelectObject(dc, EmojiWord(g_items[i]) ? emojiFont : font);
            std::wstring number = std::to_wstring((i % layout.cols) + 1);
            SIZE wordSize{};
            GetTextExtentPoint32W(dc, g_items[i].c_str(), static_cast<int>(g_items[i].size()), &wordSize);
            if (selected) {
                const int pillRight = wordLeft + wordSize.cx + Px(8);
                RECT pill{left + Px(4), top + Px(3), pillRight < chip.right - Px(2) ? pillRight : chip.right - Px(2), textBottom - Px(1)};
                const int radius = (pill.bottom - pill.top) / 2;
                PaintRound(dc, pill, radius > 0 ? radius : Px(8), kGreen);
                SetTextColor(dc, RGB(255, 255, 255));
            } else if (numbered) {
                SetTextColor(dc, kGreen);
            }
            if (numbered) {
                RECT numberRect{left + Px(8), textTop, left + Px(8) + layout.numberW, textBottom};
                DrawTextW(dc, number.c_str(), -1, &numberRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            }
            if (!selected) SetTextColor(dc, kInk);
            RECT wordRect{wordLeft, textTop, chip.right - Px(4), textBottom};
            DrawCandidateWord(dc, wordRect, g_items[i]);
            g_hits.push_back(chip);
        }
    } else {
        const SingleRowPlan row = PlanSingleRow(dc, font, fontPx, width);
        const int count = row.count;
        const bool glyphs = count > 1 && SingleGlyphRow(count);
        const int numberGap = glyphs ? Px(8) : Px(2);
        int used = 0;
        std::vector<int> widths(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            widths[static_cast<size_t>(i)] = ChipNatural(dc, font, fontPx, i, numberGap);
            used += widths[static_cast<size_t>(i)];
        }
        int gap = Px(4);
        int slack = 0;
        if (glyphs) {
            const int budget = width * 640 / 857 - row.left;
            const int room = budget - used;
            if (room > gap * (count - 1)) {
                gap = room / (count - 1);
                slack = room % (count - 1);
            }
        }
        int chipX = row.left;
        for (int i = 0; i < count; ++i) {
            SelectObject(dc, EmojiWord(g_items[i]) ? emojiFont : font);
            std::wstring number = std::to_wstring(i + 1);
            SIZE numberSize{};
            GetTextExtentPoint32W(dc, number.c_str(), static_cast<int>(number.size()), &numberSize);
            const int textW = widths[static_cast<size_t>(i)];
            RECT chip{chipX, pad, chipX + textW, height - pad};
            const bool selected = i == g_cursor || (g_cursor < 0 && i == 0);
            if (selected) {
                const int radius = (chip.bottom - chip.top) / 2;
                PaintRound(dc, chip, radius > 0 ? radius : Px(8), kGreen);
                SetTextColor(dc, RGB(255, 255, 255));
            } else {
                SetTextColor(dc, kGreen);
            }
            RECT numberRect{chip.left + Px(4), chip.top, chip.left + Px(4) + numberSize.cx, chip.bottom};
            DrawTextW(dc, number.c_str(), -1, &numberRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (!selected) SetTextColor(dc, kInk);
            RECT wordRect{numberRect.right + numberGap, chip.top, chip.right - Px(2), chip.bottom};
            DrawCandidateWord(dc, wordRect, g_items[i]);
            const int stepGap = i + 1 < count ? gap + (i < slack ? 1 : 0) : 0;
            RECT hit = chip;
            if (stepGap > 0) hit.right = chip.right + stepGap;
            g_hits.push_back(hit);
            chipX += textW + stepGap;
        }
        DrawTools(dc, width - toolW, height);
    }
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    DeleteObject(font);
    DeleteObject(emojiFont);
}

void ShowCandidates() {
    if (!g_cand || g_items.empty()) {
        if (g_cand && IsWindowVisible(g_cand)) ShowWindow(g_cand, SW_HIDE);
        return;
    }
    UpdateDpi(g_x, g_y);
    const int fontPx = FontDevicePx();
    HDC screen = GetDC(nullptr);
    HFONT font = MakeSharpFont(fontPx, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(screen, font);
    if (g_spans.empty() && g_items.size() > 9) PackSpansIfNeeded(screen, font);
    const bool flow = !g_spans.empty();
    const bool grid = flow || g_items.size() > 9;
    int width = FixedBarWidth();
    int height = fontPx + Px(8);
    if (flow) {
        const FlowMetrics layout = LayoutFlow(screen, false, font, font);
        width = layout.width;
        height = layout.height;
    } else if (grid) {
        const GridMetrics layout = MeasureGrid(screen);
        height = layout.pad * 2 + layout.rows * layout.rowH;
    } else {
        width = SingleRowWidth(screen, font, fontPx);
    }
    SelectObject(screen, old);
    DeleteObject(font);
    ReleaseDC(nullptr, screen);
    const int textTop = g_textTop > 0 && g_textTop < g_y ? g_textTop : g_y - Px(32);
    POINT caret{g_x, g_y};
    HMONITOR monitor = MonitorFromPoint(caret, MONITOR_DEFAULTTONEAREST);
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    RECT work{};
    if (!monitor || !GetMonitorInfoW(monitor, &monitorInfo)) SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    else work = monitorInfo.rcWork;
    if (width > work.right - work.left - Px(16)) width = work.right - work.left - Px(16);
    const int gap = Px(8);
    const int spaceBelow = work.bottom - g_y;
    const int spaceAbove = textTop - work.top;
    const bool belowTight = spaceBelow < height + Px(72);
    int x = g_x;
    int y = belowTight && spaceAbove > height + gap ? textTop - height - gap : g_y + gap;
    if (x + width > work.right - Px(8)) x = work.right - width - Px(8);
    if (x < work.left + Px(4)) x = work.left + Px(4);
    if (y + height > work.bottom - Px(4)) y = work.bottom - height - Px(4);
    if (y < work.top + Px(4)) y = work.top + Px(4);
    static int lastX = -10000;
    static int lastY = -10000;
    static int lastW = 0;
    static int lastH = 0;
    const bool visible = IsWindowVisible(g_cand) != FALSE;
    const bool placeSame = visible && width == lastW && height == lastH && abs(x - lastX) < Px(4) && abs(y - lastY) < Px(4);
    if (!placeSame) {
        const UINT flags = SWP_NOACTIVATE | (visible ? SWP_NOZORDER : SWP_SHOWWINDOW);
        SetWindowPos(g_cand, visible ? HWND_TOP : HWND_TOPMOST, x, y, width, height, flags);
        const int radius = (flow || grid) ? Px(14) : height;
        if (width != lastW || height != lastH) SetWindowRgn(g_cand, CreateRoundRectRgn(0, 0, width + 1, height + 1, radius, radius), FALSE);
        lastX = x;
        lastY = y;
        lastW = width;
        lastH = height;
    }
    HideLegacyBars();
    SetTimer(g_cand, 2, 100, nullptr);
    InvalidateRect(g_cand, nullptr, FALSE);
}

void HideFloatingBar() {
    if (g_cand && IsWindowVisible(g_cand)) ShowWindow(g_cand, SW_HIDE);
}

void HideEmojiPanel();
bool SameProgram(DWORD leftPid, DWORD rightPid) {
    if (!leftPid || !rightPid) return false;
    if (leftPid == rightPid) return true;
    HANDLE left = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, leftPid);
    HANDLE right = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, rightPid);
    wchar_t leftName[MAX_PATH]{};
    wchar_t rightName[MAX_PATH]{};
    DWORD leftSize = MAX_PATH;
    DWORD rightSize = MAX_PATH;
    const bool same = left && right
        && QueryFullProcessImageNameW(left, 0, leftName, &leftSize)
        && QueryFullProcessImageNameW(right, 0, rightName, &rightSize)
        && _wcsicmp(leftName, rightName) == 0;
    if (left) CloseHandle(left);
    if (right) CloseHandle(right);
    return same;
}

RECT EmojiCloseBox(HWND hwnd) {
    RECT client{};
    GetClientRect(hwnd, &client);
    const int size = Px(28);
    return {client.right - Px(12) - size, Px(8), client.right - Px(12), Px(8) + size};
}

RECT EmojiSearchPill(HWND hwnd) {
    const RECT closer = EmojiCloseBox(hwnd);
    const int top = Px(6);
    const int height = Px(32);
    return {Px(12), top, closer.left - Px(8), top + height};
}

bool EmojiHolding() {
    if (!g_emWnd || !IsWindowVisible(g_emWnd)) return false;
    if (GetForegroundWindow() == g_emWnd) return true;
    POINT pt{};
    RECT em{};
    if (!GetCursorPos(&pt) || !GetWindowRect(g_emWnd, &em)) return false;
    return PtInRect(&em, pt) != FALSE;
}

void CloseEmojiOnOutsideClick() {
    if (!g_emWnd || !IsWindowVisible(g_emWnd)) return;
    const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    static bool wasDown = false;
    const bool pressed = down && !wasDown;
    wasDown = down;
    if (!pressed) return;
    POINT pt{};
    if (!GetCursorPos(&pt)) return;
    RECT em{};
    GetWindowRect(g_emWnd, &em);
    if (PtInRect(&em, pt)) return;
    if (g_cand && IsWindowVisible(g_cand)) {
        RECT cand{};
        GetWindowRect(g_cand, &cand);
        if (PtInRect(&cand, pt)) return;
    }
    if (g_cand && g_face.right > g_face.left) {
        POINT origin{g_face.left, g_face.top};
        ClientToScreen(g_cand, &origin);
        RECT face{origin.x, origin.y, origin.x + (g_face.right - g_face.left), origin.y + (g_face.bottom - g_face.top)};
        if (PtInRect(&face, pt)) return;
    }
    HideEmojiPanel();
}

void FollowTypingWindow() {
    CloseEmojiOnOutsideClick();
    const bool emojiOn = g_emWnd && IsWindowVisible(g_emWnd);
    const bool candOn = g_cand && IsWindowVisible(g_cand);
    if (!emojiOn && !candOn) {
        if (g_cand) KillTimer(g_cand, 2);
        return;
    }
    HWND foreground = GetForegroundWindow();
    if (!foreground) return;
    wchar_t cls[32]{};
    GetClassNameW(foreground, cls, 32);
    if (wcsncmp(cls, L"TRIME.", 6) == 0) return;
    DWORD foregroundPid = 0;
    GetWindowThreadProcessId(foreground, &foregroundPid);
    if (candOn && g_showPid && (!ProcessAlive(g_showPid) || !SameProgram(foregroundPid, static_cast<DWORD>(g_showPid)))) {
        g_owner = nullptr;
        g_showPid = 0;
        ShowWindow(g_cand, SW_HIDE);
    }
    if (!emojiOn) return;
    if (EmojiHolding()) return;
    if (SameProgram(foregroundPid, static_cast<DWORD>(g_pid))) return;
    HideEmojiPanel();
}

LRESULT CALLBACK CandProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_TIMER && wParam == 2) {
        FollowTypingWindow();
        return 0;
    }
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_MOUSEWHEEL) {
        const int delta = static_cast<short>(HIWORD(wParam));
        SendClick(delta > 0 ? "up" : "down");
        return 0;
    }
    if (msg == WM_LBUTTONUP) {
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        if (PtInRect(&g_up, point)) {
            SendClick("up");
            return 0;
        }
        if (PtInRect(&g_down, point)) {
            SendClick("down");
            return 0;
        }
        if (PtInRect(&g_face, point)) {
            ToggleEmojiPanel();
            return 0;
        }
        if (g_scroll.right > g_scroll.left && PtInRect(&g_scroll, point)) {
            const int mid = (g_scroll.top + g_scroll.bottom) / 2;
            SendClick(point.y < mid ? "-" : "=");
            return 0;
        }
        for (int i = 0; i < static_cast<int>(g_hits.size()); ++i) {
            if (PtInRect(&g_hits[i], point)) {
                SendClick(std::string("pick:") + std::to_string(i));
                return 0;
            }
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT rect{};
        GetClientRect(hwnd, &rect);
        const int width = rect.right > 0 ? rect.right : 1;
        const int height = rect.bottom > 0 ? rect.bottom : 1;
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, width, height);
        HGDIOBJ old = SelectObject(mem, bitmap);
        PaintBar(mem, width, height);
        BitBlt(dc, 0, 0, width, height, mem, 0, 0, SRCCOPY);
        SelectObject(mem, old);
        DeleteObject(bitmap);
        DeleteDC(mem);
        EndPaint(hwnd, &paint);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void PaintSwitch(HDC dc, RECT rect, bool on) {
    PaintRound(dc, rect, rect.bottom - rect.top, on ? kGreen : RGB(210, 214, 212));
    const int knob = rect.bottom - rect.top - 6;
    const int x = on ? rect.right - 3 - knob : rect.left + 3;
    HBRUSH brush = CreateSolidBrush(RGB(255, 255, 255));
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Ellipse(dc, x, rect.top + 3, x + knob, rect.top + 3 + knob);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void ApplySize(HWND hwnd, int x) {
    const int left = kNav + 72;
    const int right = kSetW - 72;
    if (x < left) x = left;
    if (x > right) x = right;
    const int size = 12 + (x - left) * 20 / (right - left > 0 ? right - left : 1);
    if (size == g_font) return;
    g_font = size < 12 ? 12 : size > 32 ? 32 : size;
    SendClick(std::string("size=") + std::to_string(g_font));
    InvalidateRect(hwnd, nullptr, FALSE);
    if (g_cand && !g_items.empty()) ShowCandidates();
}

void PaintCheck(HDC dc, int x, int y, bool on) {
    RECT box{x, y, x + 22, y + 22};
    if (!on) {
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(206, 210, 208));
        HGDIOBJ old = SelectObject(dc, pen);
        SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, box.left, box.top, box.right, box.bottom, 6, 6);
        SelectObject(dc, old);
        DeleteObject(pen);
        return;
    }
    PaintRound(dc, box, 6, kGreen);
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
    HGDIOBJ old = SelectObject(dc, pen);
    MoveToEx(dc, x + 5, y + 11, nullptr);
    LineTo(dc, x + 9, y + 16);
    LineTo(dc, x + 17, y + 6);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void DrawTextLine(HDC dc, RECT rect, const wchar_t *text, COLORREF color, UINT format) {
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &rect, format);
}

std::wstring g_importNote = L"导入搜狗 scel 或文本。只收 2 到 6 字的行话，不收唱词碎片。";

RECT ImportButton() {
    return RECT{kNav + 28, 640, kNav + 300, 700};
}

std::string BrokerOnce(const std::string &key) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return {};
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return {};
    DWORD timeout = 20000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(47321);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    std::string reply;
    if (connect(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0) {
        const std::string line = std::string("{\"pid\":\"dict\",\"key\":\"") + JsonEscape(key) + "\"}\n";
        send(sock, line.data(), static_cast<int>(line.size()), 0);
        char buffer[8192];
        const int got = recv(sock, buffer, sizeof(buffer) - 1, 0);
        if (got > 0) reply.assign(buffer, buffer + got);
    }
    closesocket(sock);
    return reply;
}

void ImportUserDict(HWND hwnd) {
    wchar_t file[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"词库 (*.scel;*.txt)\0*.scel;*.txt\0\0";
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!GetOpenFileNameW(&ofn)) return;
    g_importNote = L"正在导入…";
    InvalidateRect(hwnd, nullptr, TRUE);
    UpdateWindow(hwnd);
    const int count = WideCharToMultiByte(CP_UTF8, 0, file, -1, nullptr, 0, nullptr, nullptr);
    std::string utf8(count > 1 ? static_cast<size_t>(count - 1) : 0, '\0');
    if (count > 1) WideCharToMultiByte(CP_UTF8, 0, file, -1, utf8.data(), count, nullptr, nullptr);
    const std::string reply = BrokerOnce(std::string("dict:") + utf8);
    const std::string note = Field(reply, "preedit");
    if (note.empty()) g_importNote = L"导入没有成功";
    else {
        const int wide = MultiByteToWideChar(CP_UTF8, 0, note.data(), static_cast<int>(note.size()), nullptr, 0);
        std::wstring text(wide > 0 ? static_cast<size_t>(wide) : 0, L'\0');
        if (wide > 0) MultiByteToWideChar(CP_UTF8, 0, note.data(), static_cast<int>(note.size()), text.data(), wide);
        g_importNote = text;
    }
    InvalidateRect(hwnd, nullptr, TRUE);
}

LRESULT CALLBACK SettingsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const wchar_t *pages[] = {L"输入", L"常用语", L"外观", L"快捷键", L"工具栏"};
    const wchar_t *phrases[] = {L"你好", L"谢谢", L"早上好", L"再见", L"在吗", L"好的", L"收到", L"没问题", L"不知道", L"知道了", L"怎么了", L"为什么", L"不好意思", L"对不起", L"没关系", L"不客气", L"辛苦了", L"麻烦你", L"请问", L"等一下", L"马上到", L"稍等", L"一会儿见", L"晚安"};
    if (msg == WM_LBUTTONDOWN || msg == WM_MOUSEMOVE || msg == WM_LBUTTONUP) {
        const int x = static_cast<short>(LOWORD(lParam));
        const int y = static_cast<short>(HIWORD(lParam));
        const bool up = msg == WM_LBUTTONUP;
        if (g_page == 2 && (msg == WM_LBUTTONDOWN || g_sliding)) {
            const int bandTop = 76 + g_font + 110;
            if (y >= bandTop && y <= bandTop + 90) {
                if (msg == WM_LBUTTONDOWN) {
                    g_sliding = true;
                    SetCapture(hwnd);
                }
                ApplySize(hwnd, x);
                if (up) {
                    g_sliding = false;
                    ReleaseCapture();
                }
                return 0;
            }
        }
        if (!up) return DefWindowProcW(hwnd, msg, wParam, lParam);
        if (x >= kSetW - 56 && y <= 56) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        if (x < kNav && y >= 108) {
            const int index = (y - 108) / 74;
            if (index >= 0 && index < 5) {
                g_page = index;
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            return 0;
        }
        if (g_page == 0 && x > kNav) {
            const int row = (y - 92) / 80;
            if (row >= 0 && row < 8) {
                g_on[row] = !g_on[row];
                SendClick(std::string("g:") + kIds[row]);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
        } else if (g_page == 1 && x > kNav) {
            RECT button = ImportButton();
            if (PtInRect(&button, POINT{x, y})) {
                ImportUserDict(hwnd);
                return 0;
            }
            const int colW = (kSetW - kNav - 56 - 36) / 4;
            const int col = (x - kNav - 28) / colW;
            const int row = (y - 124) / 76;
            const int index = row * 4 + col;
            if (col >= 0 && col < 4 && index >= 0 && index < 24) SendClick(std::string("phrase:") + std::to_string(index));
        } else if (g_page == 3 && x > kNav) {
            const int row = (y - 92) / 80;
            const char *ids[] = {"shift", "ctrl", "punct", "width", "script", "vmode"};
            if (row >= 0 && row < 6) {
                g_hotOn[row] = !g_hotOn[row];
                SendClick(std::string("hot:") + ids[row]);
                InvalidateRect(hwnd, nullptr, TRUE);
            }
        } else if (g_page == 4 && x > kNav) {
            if (y >= 88 && y < 176) {
                g_barOn = !g_barOn;
                SendClick("bar:hide");
                InvalidateRect(hwnd, nullptr, TRUE);
            } else if (y >= 330) {
                const int tile = (x - kNav - 36) / 156;
                const char *ids[] = {"mode", "punct", "width", "script", "emoji"};
                if (tile >= 0 && tile < 5) {
                    g_tileOn[tile] = !g_tileOn[tile];
                    SendClick(std::string("bar:") + ids[tile]);
                    InvalidateRect(hwnd, nullptr, TRUE);
                }
            }
        }
        return 0;
    }
    if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
    PAINTSTRUCT paint;
    HDC dc = BeginPaint(hwnd, &paint);
    RECT rect;
    GetClientRect(hwnd, &rect);
    HBRUSH paper = CreateSolidBrush(RGB(244, 245, 247));
    FillRect(dc, &rect, paper);
    DeleteObject(paper);
    RECT nav{0, 0, kNav, rect.bottom};
    HBRUSH side = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &nav, side);
    DeleteObject(side);
    SetBkMode(dc, TRANSPARENT);
    HFONT titleFont = CreateFontW(34, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT nameFont = CreateFontW(22, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT noteFont = CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, nameFont);
    PaintRound(dc, RECT{22, 26, 62, 66}, 16, kGreen);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT mark{22, 26, 62, 66};
    DrawTextW(dc, L"T", -1, &mark, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, kInk);
    RECT brand{74, 22, kNav - 16, 70};
    DrawTextW(dc, L"TR输入法", -1, &brand, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    for (int i = 0; i < 5; ++i) {
        RECT item{16, 108 + i * 74, kNav - 16, 172 + i * 74};
        if (i == g_page) PaintRound(dc, item, 12, kGreen);
        SetTextColor(dc, i == g_page ? RGB(255, 255, 255) : kInk);
        RECT label{item.left + 22, item.top, item.right - 12, item.bottom};
        DrawTextW(dc, pages[i], -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    }
    SelectObject(dc, titleFont);
    SetTextColor(dc, kInk);
    RECT pageTitle{kNav + 28, 18, kSetW - 64, 64};
    DrawTextW(dc, pages[g_page], -1, &pageTitle, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, RGB(120, 120, 124));
    RECT close{kSetW - 48, 18, kSetW - 16, 50};
    DrawTextW(dc, L"×", -1, &close, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    const wchar_t *inputNames[] = {L"中文标点", L"全角", L"词语联想", L"自学习", L"英文候选", L"自定义短语", L"模糊拼音", L"自动纠错"};
    const wchar_t *inputNotes[] = {L"逗号句号用中文", L"字母数字用全角", L"选中上屏后，给出你常接的下一个词", L"记住你选过的词，越常用越靠前", L"英文单词出现在候选里", L"自己的缩写可以直接出", L"平卷舌、前后鼻音可混打", L"的地得、错别字、标点打完自动改"};
    const wchar_t *hotNames[] = {L"使用 Shift 切换中英文", L"使用 Ctrl 切换中英文", L"中英文标点切换", L"全半角切换", L"简繁体切换", L"V 模式"};
    const wchar_t *hotKeys[] = {L"Shift", L"Ctrl", L"Ctrl + .", L"Shift + 空格", L"Ctrl + Shift + F", L"V"};
    const wchar_t *tileNames[] = {L"中英切换", L"标点", L"全半角", L"简繁", L"表情"};
    if (g_page == 0 || g_page == 3) {
        const int count = g_page == 0 ? 8 : 6;
        const int rowH = 80;
        RECT card{kNav + 28, 84, kSetW - 28, 84 + count * rowH + 16};
        PaintRound(dc, card, 20, RGB(255, 255, 255));
        for (int i = 0; i < count; ++i) {
            RECT row{card.left + 10, card.top + 8 + i * rowH, card.right - 10, card.top + 8 + (i + 1) * rowH};
            SelectObject(dc, nameFont);
            DrawTextLine(dc, RECT{row.left + 22, row.top + 10, row.right - 130, row.top + 46}, g_page == 0 ? inputNames[i] : hotNames[i], kInk, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, noteFont);
            DrawTextLine(dc, RECT{row.left + 22, row.top + 44, row.right - 130, row.bottom - 8}, g_page == 0 ? inputNotes[i] : hotKeys[i], RGB(55, 84, 68), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            if (g_page == 0) {
                const int mid = (row.top + row.bottom) / 2;
                RECT knob{row.right - 92, mid - 18, row.right - 22, mid + 18};
                PaintSwitch(dc, knob, g_on[i]);
            } else PaintCheck(dc, row.right - 56, row.top + 32, g_hotOn[i]);
        }
    } else if (g_page == 1) {
        SelectObject(dc, noteFont);
        DrawTextLine(dc, RECT{kNav + 32, 84, kSetW - 32, 118}, L"点一下，就写进正在打的地方", RGB(55, 84, 68), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, nameFont);
        const int chipW = (kSetW - kNav - 56 - 36) / 4;
        for (int i = 0; i < 24; ++i) {
            RECT chip{kNav + 28 + (i % 4) * chipW, 124 + (i / 4) * 76, kNav + 28 + (i % 4) * chipW + chipW - 14, 188 + (i / 4) * 76};
            PaintRound(dc, chip, 16, RGB(255, 255, 255));
            DrawTextLine(dc, chip, phrases[i], kInk, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        RECT button = ImportButton();
        PaintRound(dc, button, 16, kGreen);
        SelectObject(dc, nameFont);
        DrawTextLine(dc, button, L"导入词库", RGB(255, 255, 255), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, noteFont);
        DrawTextLine(dc, RECT{button.right + 16, button.top, kSetW - 28, button.bottom}, g_importNote.c_str(), RGB(55, 84, 68), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else if (g_page == 2) {
        RECT preview{kNav + 24, 76, kSetW - 24, 76 + g_font + 92};
        PaintRound(dc, preview, 18, RGB(210, 240, 224));
        RECT sample{preview.left + 28, (preview.top + preview.bottom) / 2 - (g_font + 16) / 2, preview.right - 28, (preview.top + preview.bottom) / 2 + (g_font + 16) / 2};
        PaintRound(dc, sample, 16, RGB(255, 255, 255));
        HFONT sampleFont = CreateFontW(g_font, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        SelectObject(dc, sampleFont);
        RECT first{sample.left + 12, sample.top, sample.left + 150, sample.bottom};
        PaintRound(dc, RECT{sample.left + 8, sample.top + 6, sample.left + 132, sample.bottom - 6}, 12, kGreen);
        DrawTextLine(dc, RECT{sample.left + 16, sample.top, sample.left + 124, sample.bottom}, L"1 你好", RGB(255, 255, 255), DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DrawTextLine(dc, RECT{sample.left + 148, sample.top, sample.right - 12, sample.bottom}, L"2 谢谢    3 在吗", kInk, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        DeleteObject(sampleFont);
        RECT sizeCard{kNav + 24, preview.bottom + 18, kSetW - 24, preview.bottom + 150};
        PaintRound(dc, sizeCard, 18, RGB(255, 255, 255));
        SelectObject(dc, nameFont);
        DrawTextLine(dc, RECT{sizeCard.left + 22, sizeCard.top + 12, sizeCard.right - 22, sizeCard.top + 44}, L"候选字大小", kInk, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        const int trackLeft = kNav + 72;
        const int trackRight = kSetW - 72;
        const int trackY = sizeCard.top + 78;
        HPEN trackPen = CreatePen(PS_SOLID, 4, RGB(214, 216, 214));
        HGDIOBJ oldPen = SelectObject(dc, trackPen);
        MoveToEx(dc, trackLeft, trackY, nullptr);
        LineTo(dc, trackRight, trackY);
        SelectObject(dc, oldPen);
        DeleteObject(trackPen);
        const int thumb = trackLeft + (g_font - 12) * (trackRight - trackLeft) / 20;
        HBRUSH thumbBrush = CreateSolidBrush(RGB(255, 255, 255));
        HPEN thumbEdge = CreatePen(PS_SOLID, 2, RGB(190, 194, 192));
        SelectObject(dc, thumbBrush);
        SelectObject(dc, thumbEdge);
        POINT diamond[4] = {{thumb, trackY - 12}, {thumb + 10, trackY}, {thumb, trackY + 12}, {thumb - 10, trackY}};
        Polygon(dc, diamond, 4);
        DeleteObject(thumbBrush);
        DeleteObject(thumbEdge);
        SelectObject(dc, noteFont);
        DrawTextLine(dc, RECT{trackLeft - 8, trackY + 18, trackLeft + 56, trackY + 48}, L"最小", RGB(55, 84, 68), DT_LEFT | DT_TOP | DT_SINGLELINE);
        DrawTextLine(dc, RECT{thumb - 28, trackY + 18, thumb + 32, trackY + 48}, L"默认", RGB(55, 84, 68), DT_CENTER | DT_TOP | DT_SINGLELINE);
        DrawTextLine(dc, RECT{trackRight - 56, trackY + 18, trackRight + 8, trackY + 48}, L"最大", RGB(55, 84, 68), DT_RIGHT | DT_TOP | DT_SINGLELINE);
    } else if (g_page == 4) {
        RECT card{kNav + 28, 84, kSetW - 28, 176};
        PaintRound(dc, card, 20, RGB(255, 255, 255));
        SelectObject(dc, nameFont);
        DrawTextLine(dc, RECT{card.left + 26, card.top, card.right - 120, card.bottom}, L"在桌面显示工具栏", kInk, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        PaintSwitch(dc, RECT{card.right - 100, card.top + 26, card.right - 28, card.bottom - 26}, g_barOn);
        RECT band{kNav + 28, 196, kSetW - 28, 312};
        PaintRound(dc, band, 20, RGB(210, 240, 224));
        PaintRound(dc, RECT{band.left + 160, band.top + 28, band.right - 160, band.bottom - 28}, 18, RGB(255, 255, 255));
        SelectObject(dc, nameFont);
        DrawTextLine(dc, RECT{band.left + 160, band.top + 28, band.right - 160, band.bottom - 28}, L"中      。      半      简      ☺", kGreen, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        for (int i = 0; i < 5; ++i) {
            RECT tile{kNav + 36 + i * 156, 332, kNav + 36 + i * 156 + 140, 470};
            PaintRound(dc, tile, 20, RGB(255, 255, 255));
            SelectObject(dc, nameFont);
            DrawTextLine(dc, RECT{tile.left, tile.top + 36, tile.right, tile.top + 84}, tileNames[i], kInk, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            PaintCheck(dc, (tile.left + tile.right) / 2 - 11, tile.bottom - 48, g_tileOn[i]);
        }
    }
    SelectObject(dc, old);
    DeleteObject(titleFont);
    DeleteObject(nameFont);
    DeleteObject(noteFont);
    EndPaint(hwnd, &paint);
    return 0;
}

void HandleLine(const std::string &line) {
    const std::string cmd = Field(line, "cmd");
    const std::string pid = Field(line, "pid");
    const int incomingPid = pid.empty() ? 0 : atoi(pid.c_str());
    if (cmd == "mode") {
        const std::string mode = Field(line, "mode");
        if (mode == "off") {
            if (incomingPid) {
                g_modePids.erase(std::remove_if(g_modePids.begin(), g_modePids.end(), [&](const ModePid &item) { return item.pid == incomingPid; }), g_modePids.end());
                if (incomingPid == g_modePid) g_modePid = g_modePids.empty() ? 0 : g_modePids.back().pid;
            } else {
                g_modePids.clear();
                g_modePid = 0;
            }
            SyncModeIcon();
            return;
        }
        if (incomingPid) {
            const bool english = mode == "en";
            const auto it = std::find_if(g_modePids.begin(), g_modePids.end(), [&](const ModePid &item) { return item.pid == incomingPid; });
            if (it == g_modePids.end()) g_modePids.push_back(ModePid{incomingPid, english});
            else it->english = english;
            g_modePid = incomingPid;
        }
        SyncModeIcon();
        return;
    }
    if (cmd == "hide") {
        if (g_showPid && incomingPid && incomingPid != g_showPid) return;
        g_owner = nullptr;
        g_showPid = 0;
        if (!EmojiHolding()) HideEmojiPanel();
        if (g_cand) {
            ShowWindow(g_cand, SW_HIDE);
            if (!g_emWnd || !IsWindowVisible(g_emWnd)) KillTimer(g_cand, 2);
        }
        return;
    }
    if (incomingPid) g_pid = incomingPid;
    const std::string sizeText = Field(line, "size");
    if (!sizeText.empty()) {
        int size = atoi(sizeText.c_str());
        if (size <= 0) g_autoFont = true;
        else if (size >= 12 && size <= 32) {
            g_autoFont = false;
            g_font = size;
        }
    }
    const std::string state = Field(line, "state");
    if (!state.empty()) {
        auto flag = [&](const char *key, bool &dest) {
            const std::string token = std::string(key) + "=";
            size_t at = 0;
            while ((at = state.find(token, at)) != std::string::npos) {
                if ((at == 0 || state[at - 1] == ';') && at + token.size() < state.size()) {
                    dest = state[at + token.size()] == '1';
                    return;
                }
                at += token.size();
            }
        };
        flag("shift", g_hotOn[0]);
        flag("ctrl", g_hotOn[1]);
        flag("punct", g_hotOn[2]);
        flag("width", g_hotOn[3]);
        flag("script", g_hotOn[4]);
        flag("vmode", g_hotOn[5]);
        bool hidden = !g_barOn;
        flag("hide", hidden);
        g_barOn = !hidden;
        flag("mode", g_tileOn[0]);
        flag("bpunct", g_tileOn[1]);
        flag("bwidth", g_tileOn[2]);
        flag("bscript", g_tileOn[3]);
        flag("emoji", g_tileOn[4]);
        flag("cn", g_on[0]);
        flag("fw", g_on[1]);
        flag("predict", g_on[2]);
        flag("learn", g_on[3]);
        flag("mix", g_on[4]);
        flag("custom", g_on[5]);
        flag("fuzzy", g_on[6]);
        flag("fix", g_on[7]);
    }
    if (g_settings) InvalidateRect(g_settings, nullptr, FALSE);
    if (cmd == "emoji") {
        ToggleEmojiPanel();
        return;
    }
    if (cmd == "settings") {
        if (g_settings) {
            RECT work{};
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
            const int x = work.left + ((work.right - work.left) - kSetW) / 2;
            const int y = work.top + ((work.bottom - work.top) - kSetH) / 2;
            SetWindowPos(g_settings, HWND_TOPMOST, x, y, kSetW, kSetH, SWP_SHOWWINDOW);
            SetWindowRgn(g_settings, CreateRoundRectRgn(0, 0, kSetW + 1, kSetH + 1, 24, 24), TRUE);
        }
        return;
    }
    if (cmd == "show") {
        g_items = Items(line);
        g_spans.clear();
        const std::string spans = Field(line, "spans");
        if (!spans.empty()) {
            int value = 0;
            bool any = false;
            for (char ch : spans) {
                if (ch >= '0' && ch <= '9') {
                    value = value * 10 + (ch - '0');
                    any = true;
                } else if (ch == ',') {
                    if (any && value > 0) g_spans.push_back(value);
                    value = 0;
                    any = false;
                }
            }
            if (any && value > 0) g_spans.push_back(value);
        }
        const std::string pageText = Field(line, "page");
        const std::string pagesText = Field(line, "pages");
        g_barPage = pageText.empty() ? 0 : atoi(pageText.c_str());
        g_barPages = pagesText.empty() ? 1 : atoi(pagesText.c_str());
        if (g_barPages < 1) g_barPages = 1;
        if (g_barPage < 0) g_barPage = 0;
        if (g_barPage >= g_barPages) g_barPage = g_barPages - 1;
        const std::string cursorText = Field(line, "cursor");
        g_cursor = cursorText.empty() ? 0 : atoi(cursorText.c_str());
        if (g_cursor < 0) g_cursor = 0;
        g_x = atoi(Field(line, "x").c_str());
        g_y = atoi(Field(line, "y").c_str());
        g_textRight = atoi(Field(line, "r").c_str());
        g_textTop = atoi(Field(line, "t").c_str());
        const std::string owner = Field(line, "hwnd");
        g_owner = owner.empty() ? nullptr : reinterpret_cast<HWND>(static_cast<uintptr_t>(_strtoui64(owner.c_str(), nullptr, 10)));
        g_showPid = g_pid;
        ShowCandidates();
    }
}

DWORD WINAPI ReadClient(void *param) {
    HANDLE pipe = reinterpret_cast<HANDLE>(param);
    std::string data;
    char buffer[4096];
    DWORD count = 0;
    while (ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count > 0) {
        data.append(buffer, count);
        size_t nl = data.find('\n');
        while (nl != std::string::npos) {
            auto *line = new std::string(data.substr(0, nl));
            data.erase(0, nl + 1);
            if (!g_cand || !PostMessageW(g_cand, WM_LINE, 0, reinterpret_cast<LPARAM>(line))) {
                delete line;
            }
            nl = data.find('\n');
        }
        if (data.size() > 262144) data.clear();
    }
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    return 0;
}

struct EmItem {
    const wchar_t *ch;
    const wchar_t *key;
    int cat;
};

const EmItem kEm[] = {
    {L"😀", L"笑 开心 微笑 xiao kaixin weixiao", 1}, {L"😃", L"笑 哈哈 haha xiao", 1}, {L"😄", L"大笑 daxiao xiao", 1},
    {L"😁", L"嘻嘻 嘿嘿 xixi heihei", 1}, {L"😆", L"哈哈 笑 haha xiao", 1}, {L"😅", L"尴尬 汗 ganga han", 1},
    {L"🤣", L"笑死 爆笑 xiaosi baoxiao", 1}, {L"😂", L"笑哭 xiaoku xiao", 1}, {L"🙂", L"微笑 weixiao", 1},
    {L"😉", L"眨眼 调皮 zhay an diaopi", 1}, {L"😊", L"害羞 微笑 haixiu weixiao", 1}, {L"😇", L"天使 tianshi", 1},
    {L"🥰", L"喜欢 爱 xihuan ai", 1}, {L"😍", L"花痴 喜欢 huachi xihuan", 1}, {L"🤩", L"星星 崇拜 xingxing", 1},
    {L"😘", L"飞吻 亲 qin feiwen", 1}, {L"😗", L"亲 qin", 1}, {L"😚", L"亲亲 qinqin", 1}, {L"😙", L"亲 qin", 1},
    {L"😋", L"好吃 舌 haochi she", 1}, {L"😛", L"吐舌 tushe", 1}, {L"😜", L"调皮 tiaopi", 1}, {L"🤪", L"疯狂 fengkuang", 1},
    {L"😝", L"吐舌 调皮 tushe", 1}, {L"🤑", L"钱 qian", 1}, {L"🤗", L"拥抱 yongbao", 1}, {L"🤭", L"偷笑 touxiao", 1},
    {L"🤫", L"安静 anjing", 1}, {L"🤔", L"思考 疑问 sikao yiwen", 1}, {L"🤐", L"闭嘴 bizui", 1}, {L"😐", L"无语 wuyu", 1},
    {L"😑", L"无语 wuyu", 1}, {L"😏", L"得意 deyi", 1}, {L"😒", L"不屑 buxie", 1}, {L"🙄", L"白眼 baiyan", 1},
    {L"😬", L"尴尬 ganga", 1}, {L"😌", L"安心 anxin", 1}, {L"😔", L"失落 shiluo", 1}, {L"😪", L"困 kun", 1},
    {L"🤤", L"流口水 liukoushui", 1}, {L"😴", L"睡觉 shuijiao", 1}, {L"😷", L"口罩 kouzhao", 1}, {L"🤒", L"生病 shengbing", 1},
    {L"🤕", L"受伤 shoushang", 1}, {L"🤢", L"恶心 exin", 1}, {L"🤮", L"吐 tu", 1}, {L"🥵", L"热 re", 1},
    {L"🥶", L"冷 leng", 1}, {L"😵", L"晕 yun", 1}, {L"🤯", L"爆炸 震惊 baozha zhenjing", 1}, {L"🤠", L"牛仔 niuzai", 1},
    {L"😎", L"酷 墨镜 ku mojing", 1}, {L"🤓", L"书呆 shudai", 1}, {L"🧐", L"观察 guancha", 1}, {L"😕", L"困惑 kunhuo", 1},
    {L"😟", L"担心 danxin", 1}, {L"🙁", L"不开心 bukaixin", 1}, {L"😮", L"惊讶 jingya", 1}, {L"😯", L"惊讶 jingya", 1},
    {L"😲", L"震惊 zhenjing", 1}, {L"😳", L"脸红 lianhong", 1}, {L"🥺", L"可怜 kelian qiu", 1}, {L"😦", L"啊 a", 1},
    {L"😧", L"啊 a", 1}, {L"😨", L"害怕 haipa", 1}, {L"😰", L"紧张 jinzhang", 1}, {L"😥", L"失望 shiwang", 1},
    {L"😢", L"哭 ku sad", 1}, {L"😭", L"大哭 daku ku", 1}, {L"😱", L"吓 xia", 1}, {L"😖", L"难受 nanshou", 1},
    {L"😣", L"痛苦 tongku", 1}, {L"😞", L"失望 shiwang", 1}, {L"😓", L"汗 han", 1}, {L"😩", L"累 lei", 1},
    {L"😫", L"累 lei", 1}, {L"🥱", L"困 kun", 1}, {L"😤", L"生气 shengqi", 1}, {L"😡", L"愤怒 fennu", 1},
    {L"😠", L"生气 shengqi", 1}, {L"🤬", L"骂 ma", 1}, {L"😈", L"坏 huai", 1}, {L"👿", L"恶魔 emo", 1},
    {L"💀", L"骷髅 kulou", 1}, {L"☠️", L"骷髅 kulou", 1}, {L"💩", L"便便 bianbian", 1}, {L"🤡", L"小丑 xiaochou", 1},
    {L"👻", L"鬼 gui", 1}, {L"👽", L"外星人 waixingren", 1}, {L"🤖", L"机器人 jiqiren", 1}, {L"😺", L"猫笑 mao", 1},
    {L"👋", L"挥手 你好 huishou nihao", 2}, {L"🤚", L"手 shou", 2}, {L"✋", L"手 shou", 2}, {L"🖖", L"瓦肯 waken", 2},
    {L"👌", L"好 ok hao", 2}, {L"🤌", L"捏 nie", 2}, {L"🤏", L"一点 yidian", 2}, {L"✌️", L"耶 ye", 2},
    {L"🤞", L"幸运 xingyun", 2}, {L"🤟", L"爱你 aini", 2}, {L"🤘", L"摇滚 yaogun", 2}, {L"🤙", L"打电话 dianhua", 2},
    {L"👈", L"左 zuo", 2}, {L"👉", L"右 you", 2}, {L"👆", L"上 shang", 2}, {L"👇", L"下 xia", 2},
    {L"👍", L"赞 好 zan hao", 2}, {L"👎", L"踩 cai", 2}, {L"✊", L"拳头 quantou", 2}, {L"👊", L"拳头 quantou", 2},
    {L"👏", L"鼓掌 guzhang", 2}, {L"🙌", L"举手 jushou", 2}, {L"👐", L"手 shou", 2}, {L"🤲", L"手 shou", 2},
    {L"🤝", L"握手 woshou", 2}, {L"🙏", L"谢谢 拜托 xiexie baituo", 2}, {L"💪", L"加油 肌肉 jiayou jirou", 2},
    {L"❤️", L"爱心 喜欢 aixin xihuan", 3}, {L"🧡", L"爱心 aixin", 3}, {L"💛", L"爱心 aixin", 3}, {L"💚", L"爱心 aixin", 3},
    {L"💙", L"爱心 aixin", 3}, {L"💜", L"爱心 aixin", 3}, {L"🖤", L"爱心 aixin", 3}, {L"🤍", L"爱心 aixin", 3},
    {L"💔", L"心碎 xinsui", 3}, {L"❣️", L"心 xin", 3}, {L"💕", L"心 xin", 3}, {L"💞", L"心 xin", 3},
    {L"💓", L"心跳 xintiao", 3}, {L"💗", L"心 xin", 3}, {L"💖", L"心 xin", 3}, {L"💘", L"丘比特 qiubite", 3},
    {L"💝", L"礼物 心 liwu xin", 3}, {L"💟", L"心 xin", 3}, {L"💋", L"唇 wen", 3}, {L"💌", L"情书 qingshu", 3},
    {L"🐶", L"狗 gou", 4}, {L"🐱", L"猫 mao", 4}, {L"🐭", L"鼠 shu", 4}, {L"🐹", L"仓鼠 cangshu", 4},
    {L"🐰", L"兔 tu", 4}, {L"🦊", L"狐狸 huli", 4}, {L"🐻", L"熊 xiong", 4}, {L"🐼", L"熊猫 xiongmao", 4},
    {L"🐨", L"考拉 kaola", 4}, {L"🐯", L"虎 hu", 4}, {L"🦁", L"狮 shi", 4}, {L"🐮", L"牛 niu", 4},
    {L"🐷", L"猪 zhu", 4}, {L"🐸", L"蛙 wa", 4}, {L"🐵", L"猴 hou", 4}, {L"🐔", L"鸡 ji", 4},
    {L"🐧", L"企鹅 qie", 4}, {L"🐦", L"鸟 niao", 4}, {L"🐤", L"小鸡 xiaoji", 4}, {L"🦄", L"独角兽 dujiao", 4},
    {L"🐝", L"蜜蜂 mifeng", 4}, {L"🦋", L"蝴蝶 hudie", 4}, {L"🐢", L"龟 gui", 4}, {L"🐍", L"蛇 she", 4},
    {L"🐙", L"章鱼 zhangyu", 4}, {L"🐠", L"鱼 yu", 4}, {L"🐬", L"海豚 haitun", 4}, {L"🐳", L"鲸 jing", 4},
    {L"🌸", L"花 hua", 4}, {L"🌹", L"玫瑰 meigui", 4}, {L"🌻", L"向日葵 xiangrikui", 4}, {L"🌈", L"彩虹 caihong", 4},
    {L"⭐", L"星 xing", 4}, {L"🌙", L"月亮 yueliang", 4}, {L"☀️", L"太阳 taiyang", 4}, {L"⚡", L"闪电 shandian", 4},
    {L"🍎", L"苹果 pingguo", 5}, {L"🍊", L"橙 cheng", 5}, {L"🍋", L"柠檬 ningmeng", 5}, {L"🍌", L"香蕉 xiangjiao", 5},
    {L"🍉", L"西瓜 xigua", 5}, {L"🍇", L"葡萄 putao", 5}, {L"🍓", L"草莓 caomei", 5}, {L"🍑", L"桃 tao", 5},
    {L"🍒", L"樱桃 yingtao", 5}, {L"🥝", L"猕猴桃 mihoutao", 5}, {L"🍅", L"番茄 fanqie", 5}, {L"🥑", L"牛油果 niuyouguo", 5},
    {L"🌽", L"玉米 yumi", 5}, {L"🥕", L"萝卜 luobo", 5}, {L"🍞", L"面包 mianbao", 5}, {L"🧀", L"奶酪 nailao", 5},
    {L"🍔", L"汉堡 hanbao", 5}, {L"🍟", L"薯条 shutiao", 5}, {L"🍕", L"披萨 pisa", 5}, {L"🌭", L"热狗 regou", 5},
    {L"🌮", L"塔可 take", 5}, {L"🍜", L"面 mian", 5}, {L"🍣", L"寿司 shousi", 5}, {L"🍱", L"便当 biandang", 5},
    {L"🍦", L"冰淇淋 bingqilin", 5}, {L"🍩", L"甜甜圈 tiantianquan", 5}, {L"🍪", L"饼干 binggan", 5}, {L"🎂", L"蛋糕 dangao", 5},
    {L"☕", L"咖啡 kafei", 5}, {L"🍺", L"啤酒 pijiu", 5}, {L"🍻", L"干杯 ganbei", 5}, {L"🍷", L"红酒 hongjiu", 5},
    {L"⚽", L"足球 zuqiu", 6}, {L"🏀", L"篮球 lanqiu", 6}, {L"🏈", L"橄榄球 ganlanqiu", 6}, {L"⚾", L"棒球 bangqiu", 6},
    {L"🎾", L"网球 wangqiu", 6}, {L"🏐", L"排球 paiqiu", 6}, {L"🏓", L"乒乓 pingpang", 6}, {L"🏸", L"羽毛球 yumaoqiu", 6},
    {L"🥊", L"拳击 quanji", 6}, {L"🎯", L"靶 ba", 6}, {L"🎮", L"游戏 youxi", 6}, {L"🎲", L"骰子 touzi", 6},
    {L"🎸", L"吉他 jita", 6}, {L"🎹", L"钢琴 gangqin", 6}, {L"🎤", L"话筒 huatong", 6}, {L"🎧", L"耳机 erji", 6},
    {L"🎬", L"电影 dianying", 6}, {L"🎨", L"画画 huahua", 6}, {L"🎉", L"庆祝 qingzhu", 6}, {L"🎊", L"庆祝 qingzhu", 6},
    {L"🎁", L"礼物 liwu", 6}, {L"🏆", L"奖杯 jiangbei", 6}, {L"🥇", L"金牌 jinpai", 6}, {L"🏅", L"奖牌 jiangpai", 6},
    {L"🚗", L"车 che", 7}, {L"🚕", L"出租车 chuzuche", 7}, {L"🚌", L"公交 gongjiao", 7}, {L"🚎", L"电车 dianche", 7},
    {L"🏎️", L"赛车 saiche", 7}, {L"🚓", L"警车 jingche", 7}, {L"🚑", L"救护车 jiuhuche", 7}, {L"🚒", L"消防车 xiaofangche", 7},
    {L"🚜", L"拖拉机 tuolaji", 7}, {L"🚲", L"自行车 zixingche", 7}, {L"🛵", L"摩托 motuo", 7}, {L"✈️", L"飞机 feiji", 7},
    {L"🚀", L"火箭 huojian", 7}, {L"🚁", L"直升机 zhishengji", 7}, {L"⛵", L"船 chuan", 7}, {L"🚢", L"轮船 lunchuan", 7},
    {L"🏠", L"家 jia", 7}, {L"🏢", L"楼 lou", 7}, {L"🏥", L"医院 yiyuan", 7}, {L"🏫", L"学校 xuexiao", 7},
    {L"🗼", L"塔 ta", 7}, {L"🗽", L"自由女神 ziyounvshen", 7}, {L"⛰️", L"山 shan", 7}, {L"🏖️", L"海滩 haitan", 7},
    {L"💡", L"灯 想法 deng xiangfa", 8}, {L"📱", L"手机 shouji", 8}, {L"💻", L"电脑 diannao", 8}, {L"⌨️", L"键盘 jianpan", 8},
    {L"🖥️", L"显示器 xianshiqi", 8}, {L"📷", L"相机 xiangji", 8}, {L"📺", L"电视 dianshi", 8}, {L"📻", L"收音机 shouyinji", 8},
    {L"⏰", L"闹钟 naozhong", 8}, {L"⌚", L"表 biao", 8}, {L"💰", L"钱 qian", 8}, {L"💳", L"卡 ka", 8},
    {L"📧", L"邮件 youjian", 8}, {L"📦", L"包裹 baoguo", 8}, {L"✏️", L"笔 bi", 8}, {L"📌", L"图钉 tuding", 8},
    {L"📎", L"回形针 huixingzhen", 8}, {L"✂️", L"剪刀 jiandao", 8}, {L"🔒", L"锁 suo", 8}, {L"🔑", L"钥匙 yaoshi", 8},
    {L"💊", L"药 yao", 8}, {L"🩺", L"听诊 tingzhen", 8}, {L"🧸", L"玩具 wanju", 8}, {L"🪄", L"魔法 mofa", 8},
    {L"✨", L"闪 亮 shan liang", 9}, {L"🔥", L"火 huo", 9}, {L"💯", L"满分 manfen", 9}, {L"✅", L"对 完成 dui wancheng", 9},
    {L"❌", L"错 cuo", 9}, {L"❓", L"问 wen", 9}, {L"❗", L"注意 zhuyi", 9}, {L"💤", L"睡 shui", 9},
    {L"💬", L"对话 duihua", 9}, {L"👀", L"看 kan", 9}, {L"🧠", L"脑 nao", 9}, {L"👑", L"皇冠 huangguan", 9},
    {L"💎", L"钻石 zuanshi", 9}, {L"🎵", L"音乐 yinyue", 9}, {L"🔔", L"铃 ling", 9}, {L"📌", L"标记 biaoji", 9},
    {L"🧧", L"红包 hongbao", 9}, {L"🧧", L"红包 hongbao", 6}, {L"🧨", L"鞭炮 bianpao", 9}, {L"🀄", L"麻将 majiang", 6},
};

const wchar_t *kEmTabs[] = {L"常", L"😀", L"👋", L"❤️", L"🐻", L"🍔", L"⚽", L"🚗", L"💡", L"✨", L"图"};
const wchar_t *kEmOften[] = {
    L"😀", L"😂", L"🤣", L"😍", L"😘", L"😭", L"👍", L"🙏", L"👏", L"🎉",
    L"❤️", L"🔥", L"✨", L"💯", L"✅", L"😅", L"🤔", L"😎", L"🥺", L"👌",
    L"🤝", L"💪", L"🎂", L"🎁", L"🌹", L"🍺", L"☕", L"🌙", L"🧧", L"👀",
};
constexpr int kEmTabCount = sizeof(kEmTabs) / sizeof(kEmTabs[0]);

struct EmRec {
    std::wstring ch;
    std::wstring key;
    int cat = 1;
};
std::vector<EmRec> g_emCatalog;

void EnsureEmojiCatalog() {
    if (!g_emCatalog.empty()) return;
    std::ifstream file(ExeDir() + L"\\emoji\\catalog.txt", std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    size_t at = 0;
    while (at < data.size()) {
        size_t end = data.find('\n', at);
        std::string line = data.substr(at, end == std::string::npos ? std::string::npos : end - at);
        at = end == std::string::npos ? data.size() : end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t tab1 = line.find('\t');
        const size_t tab2 = tab1 == std::string::npos ? std::string::npos : line.find('\t', tab1 + 1);
        if (tab1 == std::string::npos || tab2 == std::string::npos) continue;
        EmRec rec;
        rec.ch = FromUtf8(line.substr(0, tab1));
        rec.cat = atoi(line.c_str() + tab1 + 1);
        if (rec.cat < 1 || rec.cat > 9) rec.cat = 9;
        rec.key = FromUtf8(line.substr(tab2 + 1));
        if (!rec.ch.empty()) g_emCatalog.push_back(std::move(rec));
    }
    if (!g_emCatalog.empty()) return;
    for (const EmItem &item : kEm) g_emCatalog.push_back(EmRec{item.ch, item.key, item.cat});
}

HWND g_emEdit = nullptr;

void PlaceEmojiSearch() {
    if (!g_emWnd || !g_emEdit) return;
    const RECT pill = EmojiSearchPill(g_emWnd);
    const int textH = Px(18);
    const int y = pill.top + ((pill.bottom - pill.top) - textH) / 2;
    MoveWindow(g_emEdit, pill.left + Px(10), y, (pill.right - pill.left) - Px(20), textH, TRUE);
}
HHOOK g_emHook = nullptr;
int g_emTab = 0;
int g_emScroll = 0;
std::wstring g_emQuery;
std::vector<std::wstring> g_emRecent;
std::vector<std::wstring> g_emShown;
std::vector<RECT> g_emHits;

struct Sticker {
    std::wstring id;
    std::wstring name;
    std::wstring file;
    std::wstring album;
    int used = 0;
    int pinned = 0;
};

std::vector<Sticker> g_stickers;
std::vector<Sticker> g_stickerShown;
std::wstring g_album = L"收藏";
std::wstring g_stickerNote;
ULONGLONG g_noteUntil = 0;
HWND g_typeTarget = nullptr;
bool g_stickersLoaded = false;
RECT g_stickerAdd{};
RECT g_clipAdd{};
std::vector<std::wstring> g_albumNames;
std::vector<RECT> g_albumHits;

bool CustomStickerTab() {
    return g_emTab == kEmTabCount - 1;
}

std::wstring TrimeDir() {
    wchar_t appdata[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) return L"";
    std::wstring dir = std::wstring(appdata) + L"\\TRIME";
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW((dir + L"\\stickers").c_str(), nullptr);
    return dir;
}

std::wstring StickerPath(const Sticker &item) {
    return TrimeDir() + L"\\stickers\\" + item.file;
}

void LoadStickers() {
    g_stickers.clear();
    const std::wstring path = TrimeDir() + L"\\stickers.txt";
    FILE *file = nullptr;
    if (path.empty() || _wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    wchar_t line[1200]{};
    while (fgetws(line, 1200, file)) {
        std::wstring text = line;
        while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r')) text.pop_back();
        std::vector<std::wstring> parts;
        size_t at = 0;
        while (at <= text.size()) {
            const size_t next = text.find(L'\t', at);
            parts.push_back(text.substr(at, next == std::wstring::npos ? std::wstring::npos : next - at));
            if (next == std::wstring::npos) break;
            at = next + 1;
        }
        if (parts.size() < 3) continue;
        Sticker item;
        item.id = parts[0];
        item.name = parts[1];
        item.file = parts[2];
        item.album = parts.size() > 3 && !parts[3].empty() ? parts[3] : L"收藏";
        item.used = parts.size() > 4 ? _wtoi(parts[4].c_str()) : 0;
        item.pinned = parts.size() > 5 ? _wtoi(parts[5].c_str()) : 0;
        if (!item.id.empty() && (item.file.empty() || GetFileAttributesW(StickerPath(item).c_str()) != INVALID_FILE_ATTRIBUTES)) g_stickers.push_back(item);
    }
    fclose(file);
}

void SaveStickers() {
    const std::wstring path = TrimeDir() + L"\\stickers.txt";
    FILE *file = nullptr;
    if (path.empty() || _wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    for (const Sticker &item : g_stickers) {
        const std::wstring album = item.album.empty() ? L"收藏" : item.album;
        fwprintf(file, L"%s\t%s\t%s\t%s\t%d\t%d\n", item.id.c_str(), item.name.c_str(), item.file.c_str(), album.c_str(), item.used, item.pinned);
    }
    fclose(file);
}

void NoteSticker(const std::wstring &text) {
    g_stickerNote = text;
    g_noteUntil = GetTickCount64() + 2200;
}

void NoteTypeTarget() {
    HWND fg = GetForegroundWindow();
    if (!fg || fg == g_emWnd || fg == g_cand) return;
    wchar_t cls[64]{};
    GetClassNameW(fg, cls, 64);
    if (wcscmp(cls, L"TRIME.Emoji") == 0 || wcscmp(cls, L"TRIME.Prompt") == 0) return;
    g_typeTarget = fg;
}

std::vector<std::wstring> AlbumNames() {
    std::vector<std::wstring> names{L"收藏"};
    for (const Sticker &item : g_stickers) {
        const std::wstring name = item.album.empty() ? L"收藏" : item.album;
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    return names;
}

Sticker *FindSticker(const std::wstring &id) {
    for (Sticker &item : g_stickers) if (item.id == id) return &item;
    return nullptr;
}

std::wstring AskText(HWND owner, const wchar_t *title, const std::wstring &initial) {
    struct State { std::wstring text; bool ok = false; HWND edit = nullptr; HWND self = nullptr; };
    State state;
    state.text = initial;
    WNDCLASSW klass{};
    klass.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
        State *box = reinterpret_cast<State *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            box = reinterpret_cast<State *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(box));
        }
        if (msg == WM_CREATE && box) {
            box->self = hwnd;
            box->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", box->text.c_str(), WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 16, 36, 268, 28, hwnd, (HMENU)100, GetModuleHandleW(nullptr), nullptr);
            CreateWindowExW(0, L"BUTTON", L"确定", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 118, 78, 80, 28, hwnd, (HMENU)IDOK, GetModuleHandleW(nullptr), nullptr);
            CreateWindowExW(0, L"BUTTON", L"取消", WS_CHILD | WS_VISIBLE, 206, 78, 80, 28, hwnd, (HMENU)IDCANCEL, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(box->edit, WM_SETFONT, (WPARAM)CreateFontW(18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei"), TRUE);
            SetFocus(box->edit);
            SendMessageW(box->edit, EM_SETSEL, 0, -1);
            return 0;
        }
        if (msg == WM_COMMAND && box) {
            if (LOWORD(wParam) == IDOK) {
                wchar_t text[128]{};
                GetWindowTextW(box->edit, text, 128);
                box->text = text;
                box->ok = !box->text.empty();
                DestroyWindow(hwnd);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL) {
                box->ok = false;
                DestroyWindow(hwnd);
                return 0;
            }
        }
        if (msg == WM_CLOSE) {
            DestroyWindow(hwnd);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    };
    klass.hInstance = GetModuleHandleW(nullptr);
    klass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    klass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    klass.lpszClassName = L"TRIME.Prompt";
    RegisterClassW(&klass);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND prompt = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Prompt", title, WS_POPUP | WS_CAPTION | WS_SYSMENU, (work.left + work.right) / 2 - 160, (work.top + work.bottom) / 2 - 70, 320, 150, owner, nullptr, GetModuleHandleW(nullptr), &state);
    ShowWindow(prompt, SW_SHOW);
    EnableWindow(owner, FALSE);
    MSG msg{};
    while (IsWindow(prompt) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(prompt, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner, TRUE);
    return state.ok ? state.text : L"";
}

std::vector<std::wstring> PickPictureFiles(HWND owner) {
    wchar_t buffer[8192]{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFilter = L"图片和动图\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.webp\0\0";
    dialog.lpstrFile = buffer;
    dialog.nMaxFile = 8192;
    dialog.lpstrTitle = L"添加表情图片或 GIF";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
    std::vector<std::wstring> files;
    if (!GetOpenFileNameW(&dialog)) return files;
    const wchar_t *cursor = buffer;
    std::wstring first = cursor;
    cursor += first.size() + 1;
    if (!*cursor) {
        files.push_back(first);
        return files;
    }
    while (*cursor) {
        std::wstring name = cursor;
        files.push_back(first + L"\\" + name);
        cursor += name.size() + 1;
    }
    return files;
}

void AddStickerFiles(HWND owner) {
    const std::vector<std::wstring> files = PickPictureFiles(owner);
    const std::wstring dir = TrimeDir() + L"\\stickers\\";
    int added = 0;
    int skipped = 0;
    for (const std::wstring &file : files) {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &info)) continue;
        if (info.nFileSizeHigh || info.nFileSizeLow > 15u * 1024u * 1024u) {
            skipped += 1;
            continue;
        }
        const wchar_t *slash = wcsrchr(file.c_str(), L'\\');
        const wchar_t *base = slash ? slash + 1 : file.c_str();
        const wchar_t *dot = wcsrchr(base, L'.');
        std::wstring ext = dot ? dot : L".png";
        for (wchar_t &ch : ext) ch = static_cast<wchar_t>(towlower(ch));
        if (ext != L".png" && ext != L".jpg" && ext != L".jpeg" && ext != L".gif" && ext != L".bmp" && ext != L".webp") continue;
        Sticker item;
        item.id = std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(g_stickers.size() + added);
        item.file = item.id + ext;
        item.name = dot ? std::wstring(base, dot) : base;
        item.album = g_album.empty() ? L"收藏" : g_album;
        if (!CopyFileW(file.c_str(), (dir + item.file).c_str(), FALSE)) continue;
        g_stickers.insert(g_stickers.begin(), item);
        added += 1;
    }
    if (added) SaveStickers();
    if (added && skipped) NoteSticker(L"已添加 " + std::to_wstring(added) + L" 张，" + std::to_wstring(skipped) + L" 张超过 15MB 已跳过");
    else if (added) NoteSticker(L"已添加 " + std::to_wstring(added) + L" 张");
    else if (skipped) NoteSticker(L"文件超过 15MB，没有添加");
}

bool CopyPicture(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    const DWORD size = GetFileSize(file, nullptr);
    HGLOBAL raw = size && size != INVALID_FILE_SIZE ? GlobalAlloc(GMEM_MOVEABLE, size) : nullptr;
    if (raw) {
        void *bits = GlobalLock(raw);
        DWORD read = 0;
        ReadFile(file, bits, size, &read, nullptr);
        GlobalUnlock(raw);
        if (read != size) {
            GlobalFree(raw);
            raw = nullptr;
        }
    }
    CloseHandle(file);
    std::wstring lower = path;
    for (wchar_t &ch : lower) ch = static_cast<wchar_t>(towlower(ch));
        const bool gif = lower.size() >= 4 && lower.rfind(L".gif") == lower.size() - 4;
        const bool jpg = lower.size() >= 4 && (lower.rfind(L".jpg") == lower.size() - 4 || lower.rfind(L".jpeg") == lower.size() - 5);
        const wchar_t *kind = gif ? L"GIF" : jpg ? L"JPEG" : L"PNG";
        const wchar_t *mime = gif ? L"image/gif" : jpg ? L"image/jpeg" : L"image/png";
    int width = 0;
    int height = 0;
    HBITMAP bitmap = LoadPng(path, width, height);
    if (!OpenClipboard(nullptr)) {
        if (bitmap) DeleteObject(bitmap);
        if (raw) GlobalFree(raw);
        return false;
    }
    EmptyClipboard();
    const DWORD dropBytes = static_cast<DWORD>((path.size() + 2) * sizeof(wchar_t));
    HGLOBAL dropMem = GlobalAlloc(GMEM_MOVEABLE, sizeof(DROPFILES) + dropBytes);
    if (dropMem) {
        auto *drop = static_cast<DROPFILES *>(GlobalLock(dropMem));
        drop->pFiles = sizeof(DROPFILES);
        drop->fWide = TRUE;
        memcpy(reinterpret_cast<BYTE *>(drop) + sizeof(DROPFILES), path.c_str(), (path.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(dropMem);
        SetClipboardData(CF_HDROP, dropMem);
    }
    if (raw) {
        const wchar_t *kindName = kind;
        const wchar_t *mimeName = mime;
        auto put = [&](const wchar_t *name) {
            HGLOBAL copy = GlobalAlloc(GMEM_MOVEABLE, size);
            if (!copy) return;
            void *dst = GlobalLock(copy);
            void *src = GlobalLock(raw);
            memcpy(dst, src, size);
            GlobalUnlock(src);
            GlobalUnlock(copy);
            SetClipboardData(RegisterClipboardFormatW(name), copy);
        };
        put(kindName);
        put(mimeName);
        GlobalFree(raw);
    }
    if (bitmap && width > 0 && height > 0) {
        BITMAPINFOHEADER head{};
        head.biSize = sizeof(head);
        head.biWidth = width;
        head.biHeight = height;
        head.biPlanes = 1;
        head.biBitCount = 32;
        const DWORD dibBytes = static_cast<DWORD>(width * height * 4);
        HGLOBAL dib = GlobalAlloc(GMEM_MOVEABLE, sizeof(head) + dibBytes);
        if (dib) {
            auto *block = static_cast<BYTE *>(GlobalLock(dib));
            memcpy(block, &head, sizeof(head));
            HDC screen = GetDC(nullptr);
            GetDIBits(screen, bitmap, 0, static_cast<UINT>(height), block + sizeof(head), reinterpret_cast<BITMAPINFO *>(block), DIB_RGB_COLORS);
            ReleaseDC(nullptr, screen);
            GlobalUnlock(dib);
            SetClipboardData(CF_DIB, dib);
        }
        DeleteObject(bitmap);
    }
    CloseClipboard();
    return true;
}

void PasteClipboard() {
    INPUT input[4]{};
    input[0].type = INPUT_KEYBOARD;
    input[0].ki.wVk = VK_CONTROL;
    input[1].type = INPUT_KEYBOARD;
    input[1].ki.wVk = 'V';
    input[2] = input[1];
    input[2].ki.dwFlags = KEYEVENTF_KEYUP;
    input[3] = input[0];
    input[3].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(4, input, sizeof(INPUT));
}

void InsertSticker(Sticker &item) {
    if (!CopyPicture(StickerPath(item))) {
        NoteSticker(L"这张图打不开");
        return;
    }
    if (g_typeTarget && IsWindow(g_typeTarget)) {
        const DWORD targetThread = GetWindowThreadProcessId(g_typeTarget, nullptr);
        const DWORD selfThread = GetCurrentThreadId();
        const BOOL attached = targetThread && targetThread != selfThread ? AttachThreadInput(selfThread, targetThread, TRUE) : FALSE;
        SetForegroundWindow(g_typeTarget);
        if (attached) AttachThreadInput(selfThread, targetThread, FALSE);
        Sleep(40);
    }
    PasteClipboard();
    item.used += 1;
    SaveStickers();
    NoteSticker(L"已插入「" + item.name + L"」");
}

bool SaveClipboardImage(const std::wstring &dest) {
    if (!OpenClipboard(nullptr)) return false;
    HGLOBAL mem = GetClipboardData(CF_DIB);
    if (!mem) {
        CloseClipboard();
        return false;
    }
    const void *src = GlobalLock(mem);
    const SIZE_T bytes = GlobalSize(mem);
    bool ok = false;
    if (src && bytes > sizeof(BITMAPINFOHEADER)) {
        IWICImagingFactory *wic = nullptr;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
            IWICBitmap *bitmap = nullptr;
            const auto *head = static_cast<const BITMAPINFOHEADER *>(src);
            const BYTE *pixels = static_cast<const BYTE *>(src) + head->biSize;
            if (head->biBitCount == 32 && head->biCompression == BI_RGB && SUCCEEDED(wic->CreateBitmapFromMemory(head->biWidth, std::abs(head->biHeight), GUID_WICPixelFormat32bppBGRA, head->biWidth * 4, static_cast<UINT>(bytes - head->biSize), const_cast<BYTE *>(pixels), &bitmap)) && bitmap) {
                IWICStream *stream = nullptr;
                IWICBitmapEncoder *encoder = nullptr;
                IWICBitmapFrameEncode *frame = nullptr;
                wic->CreateStream(&stream);
                if (stream && SUCCEEDED(stream->InitializeFromFilename(dest.c_str(), GENERIC_WRITE))) {
                    wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
                    if (encoder && SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) {
                        encoder->CreateNewFrame(&frame, nullptr);
                        if (frame && SUCCEEDED(frame->Initialize(nullptr)) && SUCCEEDED(frame->WriteSource(bitmap, nullptr)) && SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit())) ok = true;
                    }
                }
                if (frame) frame->Release();
                if (encoder) encoder->Release();
                if (stream) stream->Release();
                bitmap->Release();
            }
            wic->Release();
        }
    }
    GlobalUnlock(mem);
    CloseClipboard();
    return ok;
}

void AddStickerFromClipboard() {
    wchar_t dropPath[MAX_PATH]{};
    bool fromFile = false;
    if (OpenClipboard(nullptr)) {
        HANDLE drop = GetClipboardData(CF_HDROP);
        if (drop && DragQueryFileW(static_cast<HDROP>(drop), 0, dropPath, MAX_PATH)) fromFile = true;
        CloseClipboard();
    }
    if (fromFile) {
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if (GetFileAttributesExW(dropPath, GetFileExInfoStandard, &info) && !info.nFileSizeHigh && info.nFileSizeLow <= 15u * 1024u * 1024u) {
            const wchar_t *dot = wcsrchr(dropPath, L'.');
            std::wstring ext = dot ? dot : L".png";
            for (wchar_t &ch : ext) ch = static_cast<wchar_t>(towlower(ch));
            if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" || ext == L".gif" || ext == L".bmp" || ext == L".webp") {
                Sticker item;
                item.id = std::to_wstring(GetTickCount64());
                item.file = item.id + ext;
                item.name = L"剪贴板";
                item.album = g_album.empty() ? L"收藏" : g_album;
                if (CopyFileW(dropPath, StickerPath(item).c_str(), FALSE)) {
                    g_stickers.insert(g_stickers.begin(), item);
                    SaveStickers();
                    NoteSticker(L"已从剪贴板添加");
                    return;
                }
            }
        }
    }
    Sticker item;
    item.id = std::to_wstring(GetTickCount64());
    item.file = item.id + L".png";
    item.name = L"剪贴板";
    item.album = g_album.empty() ? L"收藏" : g_album;
    if (!SaveClipboardImage(StickerPath(item))) {
        NoteSticker(L"剪贴板里没有图片");
        return;
    }
    g_stickers.insert(g_stickers.begin(), item);
    SaveStickers();
    NoteSticker(L"已从剪贴板添加");
}

struct GifMovie {
    std::wstring path;
    std::vector<HBITMAP> frames;
    std::vector<int> delay;
    int width = 0;
    int height = 0;
};

std::vector<GifMovie> g_movies;

HBITMAP StickerBitmap(const std::wstring &path, int &width, int &height, bool &animated) {
    animated = path.size() >= 4 && _wcsicmp(path.c_str() + path.size() - 4, L".gif") == 0;
    if (!animated) return LoadPng(path, width, height);
    GifMovie *movie = nullptr;
    for (GifMovie &item : g_movies) if (item.path == path) movie = &item;
    if (!movie) {
        g_movies.push_back({});
        movie = &g_movies.back();
        movie->path = path;
        IWICImagingFactory *wic = nullptr;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic))) && wic) {
            IWICBitmapDecoder *decoder = nullptr;
            if (SUCCEEDED(wic->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder)) && decoder) {
                UINT count = 0;
                decoder->GetFrameCount(&count);
                if (count > 24) count = 24;
                for (UINT i = 0; i < count; ++i) {
                    IWICBitmapFrameDecode *frame = nullptr;
                    IWICFormatConverter *convert = nullptr;
                    decoder->GetFrame(i, &frame);
                    wic->CreateFormatConverter(&convert);
                    if (!frame || !convert || FAILED(convert->Initialize(frame, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.f, WICBitmapPaletteTypeCustom))) {
                        if (convert) convert->Release();
                        if (frame) frame->Release();
                        continue;
                    }
                    UINT w = 0;
                    UINT h = 0;
                    convert->GetSize(&w, &h);
                    BITMAPINFO info{};
                    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    info.bmiHeader.biWidth = static_cast<LONG>(w);
                    info.bmiHeader.biHeight = -static_cast<LONG>(h);
                    info.bmiHeader.biPlanes = 1;
                    info.bmiHeader.biBitCount = 32;
                    void *bits = nullptr;
                    HDC screen = GetDC(nullptr);
                    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
                    ReleaseDC(nullptr, screen);
                    if (bitmap && bits) convert->CopyPixels(nullptr, w * 4, w * h * 4, static_cast<BYTE *>(bits));
                    movie->frames.push_back(bitmap);
                    movie->width = static_cast<int>(w);
                    movie->height = static_cast<int>(h);
                    int delay = 100;
                    IWICMetadataQueryReader *meta = nullptr;
                    if (frame && SUCCEEDED(frame->GetMetadataQueryReader(&meta)) && meta) {
                        PROPVARIANT value{};
                        PropVariantInit(&value);
                        if (SUCCEEDED(meta->GetMetadataByName(L"/grctlext/Delay", &value)) && value.vt == VT_UI2 && value.uiVal > 1) delay = value.uiVal * 10;
                        PropVariantClear(&value);
                        meta->Release();
                    }
                    movie->delay.push_back(delay);
                    convert->Release();
                    frame->Release();
                }
                decoder->Release();
            }
            wic->Release();
        }
    }
    if (!movie || movie->frames.empty()) {
        animated = false;
        return LoadPng(path, width, height);
    }
    ULONGLONG now = GetTickCount64();
    int total = 0;
    for (int delay : movie->delay) total += delay > 20 ? delay : 100;
    int at = static_cast<int>(now % static_cast<ULONGLONG>(total > 0 ? total : 100));
    int index = 0;
    for (int i = 0; i < static_cast<int>(movie->delay.size()); ++i) {
        const int delay = movie->delay[i] > 20 ? movie->delay[i] : 100;
        if (at < delay) {
            index = i;
            break;
        }
        at -= delay;
    }
    width = movie->width;
    height = movie->height;
    animated = true;
    return movie->frames[index];
}

std::wstring EmojiRecentPath() {
    wchar_t appdata[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH)) return L"";
    std::wstring dir = std::wstring(appdata) + L"\\TRIME";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir + L"\\emoji-recent.txt";
}

void LoadRecentEmoji() {
    if (!g_emRecent.empty()) return;
    const std::wstring path = EmojiRecentPath();
    FILE *file = nullptr;
    if (path.empty() || _wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return;
    wchar_t line[16]{};
    while (fgetws(line, 16, file)) {
        std::wstring text = line;
        while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r')) text.pop_back();
        if (!text.empty()) g_emRecent.push_back(text);
    }
    fclose(file);
}

void SaveRecentEmoji() {
    const std::wstring path = EmojiRecentPath();
    FILE *file = nullptr;
    if (path.empty() || _wfopen_s(&file, path.c_str(), L"wb") != 0 || !file) return;
    for (const std::wstring &item : g_emRecent) fwprintf(file, L"%s\n", item.c_str());
    fclose(file);
}

void RememberEmoji(const std::wstring &text) {
    LoadRecentEmoji();
    g_emRecent.erase(std::remove(g_emRecent.begin(), g_emRecent.end(), text), g_emRecent.end());
    g_emRecent.insert(g_emRecent.begin(), text);
    if (g_emRecent.size() > 30) g_emRecent.resize(30);
    SaveRecentEmoji();
}

std::string Utf8Of(const std::wstring &text) {
    if (text.empty()) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], count, nullptr, nullptr);
    return out;
}

bool EmojiHit(const std::wstring &hay, const std::wstring &needle) {
    if (needle.empty()) return true;
    std::wstring text = hay;
    std::wstring want = needle;
    for (wchar_t &ch : text) ch = towlower(ch);
    for (wchar_t &ch : want) ch = towlower(ch);
    if (text.find(want) != std::wstring::npos) return true;
    size_t at = 0;
    while (at < text.size()) {
        while (at < text.size() && text[at] == L' ') ++at;
        size_t end = at;
        while (end < text.size() && text[end] != L' ') ++end;
        if (end > at) {
            const std::wstring token = text.substr(at, end - at);
            bool latin = true;
            for (wchar_t ch : token) if (ch > 127) latin = false;
            if (token.size() >= 1 && (!latin || token.size() >= 2) && want.find(token) != std::wstring::npos) return true;
        }
        at = end;
    }
    return false;
}

void AddEmoji(const std::wstring &text) {
    if (text.empty()) return;
    for (const std::wstring &item : g_emShown) if (item == text) return;
    g_emShown.push_back(text);
}

void CollectEmoji() {
    g_emShown.clear();
    LoadRecentEmoji();
    EnsureEmojiCatalog();
    if (!g_emQuery.empty()) {
        for (const std::wstring &item : g_emRecent) {
            for (const EmRec &em : g_emCatalog) {
                if (em.ch == item && (EmojiHit(em.key, g_emQuery) || EmojiHit(em.ch, g_emQuery))) AddEmoji(item);
            }
        }
        for (const EmRec &em : g_emCatalog) if (EmojiHit(em.key, g_emQuery) || EmojiHit(em.ch, g_emQuery)) AddEmoji(em.ch);
        return;
    }
    if (g_emTab == 0) {
        for (const std::wstring &item : g_emRecent) AddEmoji(item);
        for (const wchar_t *item : kEmOften) AddEmoji(item);
        return;
    }
    for (const EmRec &em : g_emCatalog) if (em.cat == g_emTab) AddEmoji(em.ch);
}

LRESULT CALLBACK EmojiProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    const int cols = 10;
    const int cell = Px(54);
    const int searchH = Px(44);
    const int tabH = Px(48);
    if (msg == WM_TIMER && wParam == 11) {
        if (!IsWindowVisible(hwnd) || !CustomStickerTab()) {
            KillTimer(hwnd, 11);
            return 0;
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) {
        POINT cursor{};
        GetCursorPos(&cursor);
        RECT box{};
        if (g_emEdit && GetWindowRect(g_emEdit, &box) && PtInRect(&box, cursor)) return MA_ACTIVATE;
        return MA_NOACTIVATE;
    }
    if (msg == WM_APP + 7) {
        HideEmojiPanel();
        return 0;
    }
    if (msg == WM_APP + 8) {
        if (!g_emQuery.empty()) g_emQuery.pop_back();
        if (g_emEdit) SetWindowTextW(g_emEdit, g_emQuery.c_str());
        g_emScroll = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_APP + 9) {
        if (g_emQuery.size() < 24) g_emQuery.push_back(static_cast<wchar_t>(wParam));
        if (g_emEdit) SetWindowTextW(g_emEdit, g_emQuery.c_str());
        g_emScroll = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_CTLCOLOREDIT) {
        SetBkColor(reinterpret_cast<HDC>(wParam), RGB(244, 246, 245));
        SetTextColor(reinterpret_cast<HDC>(wParam), RGB(23, 48, 36));
        static HBRUSH brush = CreateSolidBrush(RGB(244, 246, 245));
        return reinterpret_cast<LRESULT>(brush);
    }
    if (msg == WM_COMMAND && HIWORD(wParam) == EN_CHANGE) {
        wchar_t text[128]{};
        GetWindowTextW(g_emEdit, text, 128);
        g_emQuery = text;
        g_emScroll = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_MOUSEWHEEL) {
        g_emScroll -= static_cast<short>(HIWORD(wParam)) / 120;
        if (g_emScroll < 0) g_emScroll = 0;
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg == WM_LBUTTONDOWN) {
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        RECT closer = EmojiCloseBox(hwnd);
        if (PtInRect(&closer, point)) {
            HideEmojiPanel();
            return 0;
        }
        RECT client{};
        GetClientRect(hwnd, &client);
        if (point.y >= client.bottom - tabH) {
            const int tab = point.x * kEmTabCount / (client.right > 0 ? client.right : 1);
            if (tab >= 0 && tab < kEmTabCount) {
                g_emTab = tab;
                g_emScroll = 0;
                g_emQuery.clear();
                if (g_emEdit) SetWindowTextW(g_emEdit, L"");
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (CustomStickerTab()) {
            for (int i = 0; i < static_cast<int>(g_albumHits.size()) && i < static_cast<int>(g_albumNames.size()); ++i) {
                if (!PtInRect(&g_albumHits[i], point)) continue;
                if (g_albumNames[i] == L"+") {
                    const std::wstring name = AskText(hwnd, L"新建分组", L"");
                    if (!name.empty() && name != L"收藏") {
                        g_album = name;
                        Sticker marker;
                        marker.id = L"group-" + std::to_wstring(GetTickCount64());
                        marker.name = name;
                        marker.file = L"";
                        marker.album = name;
                        bool exists = false;
                        for (const Sticker &item : g_stickers) if ((item.album.empty() ? L"收藏" : item.album) == name && !item.file.empty()) exists = true;
                        if (!exists) {
                            g_stickers.push_back(marker);
                            SaveStickers();
                        }
                    }
                } else g_album = g_albumNames[i];
                g_emScroll = 0;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (PtInRect(&g_clipAdd, point)) {
                AddStickerFromClipboard();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (CustomStickerTab() && PtInRect(&g_stickerAdd, point)) {
            AddStickerFiles(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (CustomStickerTab()) {
            for (int i = 0; i < static_cast<int>(g_emHits.size()) && i < static_cast<int>(g_stickerShown.size()); ++i) {
                if (!PtInRect(&g_emHits[i], point)) continue;
                Sticker *real = FindSticker(g_stickerShown[i].id);
                if (real && !real->file.empty()) InsertSticker(*real);
                return 0;
            }
            return 0;
        }
        for (int i = 0; i < static_cast<int>(g_emHits.size()) && i < static_cast<int>(g_emShown.size()); ++i) {
            if (!PtInRect(&g_emHits[i], point)) continue;
            RememberEmoji(g_emShown[i]);
            SendClick(std::string("em:") + Utf8Of(g_emShown[i]));
            if (g_emTab == 0) InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return 0;
    }
    if (msg == WM_RBUTTONDOWN && CustomStickerTab()) {
        POINT point{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
        int hit = -1;
        for (int i = 0; i < static_cast<int>(g_emHits.size()) && i < static_cast<int>(g_stickerShown.size()); ++i) {
            if (PtInRect(&g_emHits[i], point)) hit = i;
        }
        if (hit < 0) return 0;
        const std::wstring id = g_stickerShown[hit].id;
        Sticker *found = FindSticker(id);
        if (!found || found->file.empty()) return 0;
        HMENU menu = CreatePopupMenu();
        HMENU groups = CreatePopupMenu();
        const std::vector<std::wstring> albums = AlbumNames();
        for (int i = 0; i < static_cast<int>(albums.size()); ++i) AppendMenuW(groups, MF_STRING | ((found->album.empty() ? L"收藏" : found->album) == albums[i] ? MF_CHECKED : 0), 100 + i, albums[i].c_str());
        AppendMenuW(menu, MF_STRING, 1, L"改名");
        AppendMenuW(menu, MF_STRING, 2, L"更换图片");
        AppendMenuW(menu, MF_STRING, 4, found->pinned ? L"取消置顶" : L"置顶");
        AppendMenuW(menu, MF_STRING, 5, L"前移");
        AppendMenuW(menu, MF_STRING, 6, L"后移");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(groups), L"移到分组");
        AppendMenuW(menu, MF_STRING, 3, L"删除");
        POINT screen = point;
        ClientToScreen(hwnd, &screen);
        const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, screen.x, screen.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (command == 1) {
            const std::wstring name = AskText(hwnd, L"修改表情名称", found->name);
            if (!name.empty()) {
                found->name = name;
                SaveStickers();
            }
        } else if (command == 2) {
            const std::vector<std::wstring> files = PickPictureFiles(hwnd);
            if (!files.empty()) {
                const std::wstring file = files[0];
                const wchar_t *dot = wcsrchr(file.c_str(), L'.');
                std::wstring ext = dot ? dot : L".png";
                for (wchar_t &ch : ext) ch = static_cast<wchar_t>(towlower(ch));
                DeleteFileW(StickerPath(*found).c_str());
                found->file = found->id + ext;
                CopyFileW(file.c_str(), StickerPath(*found).c_str(), FALSE);
                SaveStickers();
                NoteSticker(L"已更换图片");
            }
        } else if (command == 3) {
            DeleteFileW(StickerPath(*found).c_str());
            g_stickers.erase(std::remove_if(g_stickers.begin(), g_stickers.end(), [&](const Sticker &item) { return item.id == id; }), g_stickers.end());
            SaveStickers();
            NoteSticker(L"已删除");
        } else if (command == 4) {
            found->pinned = found->pinned ? 0 : 1;
            SaveStickers();
        } else if (command == 5 || command == 6) {
            auto it = g_stickers.begin();
            for (; it != g_stickers.end(); ++it) if (it->id == id) break;
            if (it != g_stickers.end()) {
                if (command == 5 && it != g_stickers.begin()) std::iter_swap(it, it - 1);
                if (command == 6 && it + 1 != g_stickers.end()) std::iter_swap(it, it + 1);
                SaveStickers();
            }
        } else if (command >= 100 && command < 100 + static_cast<int>(albums.size())) {
            found->album = albums[command - 100];
            SaveStickers();
            NoteSticker(L"已移到「" + found->album + L"」");
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    if (msg != WM_PAINT) return DefWindowProcW(hwnd, msg, wParam, lParam);
    PAINTSTRUCT paint;
    HDC screen = BeginPaint(hwnd, &paint);
    RECT client{};
    GetClientRect(hwnd, &client);
    const int bufW = client.right > 0 ? client.right : 1;
    const int bufH = client.bottom > 0 ? client.bottom : 1;
    HDC memdc = CreateCompatibleDC(screen);
    HBITMAP buffer = memdc ? CreateCompatibleBitmap(screen, bufW, bufH) : nullptr;
    HGDIOBJ oldBuffer = buffer ? SelectObject(memdc, buffer) : nullptr;
    HDC dc = buffer ? memdc : screen;
    HBRUSH paper = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &client, paper);
    DeleteObject(paper);
    HPEN edge = CreatePen(PS_SOLID, 1, RGB(220, 226, 222));
    HGDIOBJ oldEdge = SelectObject(dc, edge);
    SelectObject(dc, GetStockObject(NULL_BRUSH));
    RoundRect(dc, 1, 1, client.right - 1, client.bottom - 1, Px(18), Px(18));
    SelectObject(dc, oldEdge);
    DeleteObject(edge);
    RECT closer = EmojiCloseBox(hwnd);
    HPEN cross = CreatePen(PS_SOLID, 2, RGB(90, 110, 98));
    HGDIOBJ oldCross = SelectObject(dc, cross);
    const int cx = (closer.left + closer.right) / 2;
    const int cy = (closer.top + closer.bottom) / 2;
    const int arm = Px(5);
    MoveToEx(dc, cx - arm, cy - arm, nullptr);
    LineTo(dc, cx + arm, cy + arm);
    MoveToEx(dc, cx + arm, cy - arm, nullptr);
    LineTo(dc, cx - arm, cy + arm);
    SelectObject(dc, oldCross);
    DeleteObject(cross);
    const RECT pill = EmojiSearchPill(hwnd);
    HBRUSH field = CreateSolidBrush(RGB(244, 246, 245));
    HPEN fieldPen = CreatePen(PS_SOLID, 1, RGB(232, 236, 233));
    HGDIOBJ oldFieldPen = SelectObject(dc, fieldPen);
    HGDIOBJ oldFieldBrush = SelectObject(dc, field);
    RoundRect(dc, pill.left, pill.top, pill.right, pill.bottom, Px(16), Px(16));
    SelectObject(dc, oldFieldBrush);
    SelectObject(dc, oldFieldPen);
    DeleteObject(fieldPen);
    DeleteObject(field);
    CollectEmoji();
    if (!g_stickersLoaded) LoadStickers();
    g_stickersLoaded = true;
    g_stickerAdd = RECT{};
    g_stickerShown.clear();
    if (CustomStickerTab()) {
        for (const Sticker &item : g_stickers) {
            if (item.file.empty()) continue;
            const std::wstring album = item.album.empty() ? L"收藏" : item.album;
            if (album != g_album) continue;
            if (!g_emQuery.empty() && item.name.find(g_emQuery) == std::wstring::npos) continue;
            g_stickerShown.push_back(item);
        }
        std::stable_sort(g_stickerShown.begin(), g_stickerShown.end(), [](const Sticker &a, const Sticker &b) {
            if (a.pinned != b.pinned) return a.pinned > b.pinned;
            return a.used > b.used;
        });
    }
    const int albumH = CustomStickerTab() ? Px(36) : 0;
    const int gridTop = searchH + Px(8) + albumH;
    const int gridBottom = client.bottom - tabH;
    const int rowsFit = (gridBottom - gridTop) / cell;
    const int itemCount = CustomStickerTab() ? static_cast<int>(g_stickerShown.size()) + 1 : static_cast<int>(g_emShown.size());
    const int rows = (itemCount + cols - 1) / cols;
    if (g_emScroll > rows - rowsFit) g_emScroll = rows - rowsFit;
    if (g_emScroll < 0) g_emScroll = 0;
    g_emHits.assign(CustomStickerTab() ? g_stickerShown.size() : g_emShown.size(), RECT{});
    g_albumNames.clear();
    g_albumHits.clear();
    g_clipAdd = RECT{};
    if (CustomStickerTab()) {
        g_albumNames = AlbumNames();
        g_albumNames.push_back(L"+");
        HFONT font = CreateFontW(Px(13), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
        HGDIOBJ old = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        int x = Px(12);
        const int y = searchH + Px(4);
        for (int i = 0; i < static_cast<int>(g_albumNames.size()); ++i) {
            const bool add = g_albumNames[i] == L"+";
            const int width = add ? Px(28) : Px(18) + static_cast<int>(g_albumNames[i].size()) * Px(13);
            RECT chip{x, y, x + width, y + Px(26)};
            const bool on = !add && g_albumNames[i] == g_album;
            HBRUSH brush = CreateSolidBrush(on ? kGreen : RGB(236, 242, 238));
            FillRect(dc, &chip, brush);
            DeleteObject(brush);
            SetTextColor(dc, on ? RGB(255, 255, 255) : kInk);
            DrawTextW(dc, add ? L"+" : g_albumNames[i].c_str(), -1, &chip, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            g_albumHits.push_back(chip);
            x = chip.right + Px(6);
        }
        RECT clip{client.right - Px(78), y, client.right - Px(12), y + Px(26)};
        HBRUSH clipBrush = CreateSolidBrush(RGB(236, 242, 238));
        FillRect(dc, &clip, clipBrush);
        DeleteObject(clipBrush);
        SetTextColor(dc, kInk);
        DrawTextW(dc, L"剪贴板", -1, &clip, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        g_clipAdd = clip;
        SelectObject(dc, old);
        DeleteObject(font);
    }
    auto cellAt = [&](int index) {
        const int row = index / cols - g_emScroll;
        const int col = index % cols;
        RECT cellRect{Px(8) + col * cell, gridTop + row * cell, Px(8) + (col + 1) * cell, gridTop + (row + 1) * cell};
        const bool visible = row >= 0 && row < rowsFit;
        return std::pair<RECT, bool>{cellRect, visible};
    };
    if (CustomStickerTab()) {
        auto [addRect, addVisible] = cellAt(0);
        if (addVisible) {
            g_stickerAdd = addRect;
            HPEN plus = CreatePen(PS_SOLID, 2, kGreen);
            HGDIOBJ oldPen = SelectObject(dc, plus);
            SelectObject(dc, GetStockObject(NULL_BRUSH));
            RoundRect(dc, addRect.left + Px(8), addRect.top + Px(8), addRect.right - Px(8), addRect.bottom - Px(8), Px(12), Px(12));
            const int mx = (addRect.left + addRect.right) / 2;
            const int my = (addRect.top + addRect.bottom) / 2;
            MoveToEx(dc, mx - Px(8), my, nullptr);
            LineTo(dc, mx + Px(8), my);
            MoveToEx(dc, mx, my - Px(8), nullptr);
            LineTo(dc, mx, my + Px(8));
            SelectObject(dc, oldPen);
            DeleteObject(plus);
        }
        for (int i = 0; i < static_cast<int>(g_stickerShown.size()); ++i) {
            auto [cellRect, visible] = cellAt(i + 1);
            if (!visible) continue;
            g_emHits[i] = cellRect;
            int picW = 0;
            int picH = 0;
            bool animated = false;
            HBITMAP picture = StickerBitmap(StickerPath(g_stickerShown[i]), picW, picH, animated);
            if (picture && picW > 0 && picH > 0) {
                HDC mem = CreateCompatibleDC(dc);
                HGDIOBJ oldBmp = SelectObject(mem, picture);
                const int side = cell - Px(22);
                BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                AlphaBlend(dc, cellRect.left + Px(8), cellRect.top + Px(4), side, side, mem, 0, 0, picW, picH, blend);
                SelectObject(mem, oldBmp);
                DeleteDC(mem);
                if (!animated) DeleteObject(picture);
            }
            RECT nameRect{cellRect.left + Px(2), cellRect.bottom - Px(16), cellRect.right - Px(2), cellRect.bottom - Px(1)};
            HFONT nameFont = CreateFontW(Px(11), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ oldFont = SelectObject(dc, nameFont);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, g_stickerShown[i].pinned ? kGreen : RGB(70, 84, 76));
            DrawTextW(dc, g_stickerShown[i].name.c_str(), -1, &nameRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(dc, oldFont);
            DeleteObject(nameFont);
            if (animated) {
                RECT badge{cellRect.right - Px(28), cellRect.top + Px(4), cellRect.right - Px(2), cellRect.top + Px(16)};
                HFONT font = CreateFontW(Px(10), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
                HGDIOBJ old = SelectObject(dc, font);
                SetBkMode(dc, TRANSPARENT);
                SetTextColor(dc, kGreen);
                DrawTextW(dc, L"GIF", -1, &badge, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                SelectObject(dc, old);
                DeleteObject(font);
            }
        }
        if (g_stickerShown.empty() && g_emQuery.empty()) {
            RECT hint{Px(70), gridTop + Px(16), client.right - Px(16), gridTop + Px(48)};
            HFONT font = CreateFontW(Px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(90, 110, 98));
            DrawTextW(dc, L"点加号或「剪贴板」添加。右键可改名、置顶、换分组、删除", -1, &hint, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
        }
        bool moving = false;
        for (const Sticker &item : g_stickerShown) {
            if (item.file.size() >= 4 && _wcsicmp(item.file.c_str() + item.file.size() - 4, L".gif") == 0) moving = true;
        }
        if (moving) SetTimer(hwnd, 11, 80, nullptr);
        else KillTimer(hwnd, 11);
        if (GetTickCount64() < g_noteUntil && !g_stickerNote.empty()) {
            RECT note{Px(12), gridBottom - Px(22), client.right - Px(12), gridBottom - Px(2)};
            HFONT font = CreateFontW(Px(12), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kGreen);
            DrawTextW(dc, g_stickerNote.c_str(), -1, &note, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(dc, old);
            DeleteObject(font);
        }
    } else {
        KillTimer(hwnd, 11);
        for (int i = 0; i < static_cast<int>(g_emShown.size()); ++i) {
        auto [cellRect, visible] = cellAt(i);
        if (!visible) continue;
        g_emHits[i] = cellRect;
        HBRUSH cellPaper = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &cellRect, cellPaper);
        DeleteObject(cellPaper);
        wchar_t flagA = 0;
        wchar_t flagB = 0;
        if (!FlagLetters(g_emShown[i], flagA, flagB) || !DrawFlagImage(dc, cellRect, flagA, flagB)) {
            DrawColorGlyph(dc, cellRect, g_emShown[i].c_str(), static_cast<float>(Px(30)));
        }
        }
        if (g_emShown.empty() && !g_emQuery.empty()) {
            RECT hint{Px(24), gridTop + Px(28), client.right - Px(24), gridTop + Px(64)};
            HFONT font = CreateFontW(-Px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, RGB(120, 136, 126));
            DrawTextW(dc, L"没有找到相关表情", -1, &hint, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
        }
    }
    RECT tabs{0, client.bottom - tabH, client.right, client.bottom};
    HBRUSH bar = CreateSolidBrush(RGB(244, 246, 245));
    FillRect(dc, &tabs, bar);
    DeleteObject(bar);
    const int tabW = client.right / kEmTabCount;
    for (int i = 0; i < kEmTabCount; ++i) {
        RECT tab{i * tabW, tabs.top, (i + 1) * tabW, tabs.bottom};
        if (i == g_emTab && g_emQuery.empty()) {
            HBRUSH on = CreateSolidBrush(RGB(225, 247, 234));
            FillRect(dc, &tab, on);
            DeleteObject(on);
        }
        if (i == 0) {
            HFONT font = CreateFontW(Px(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kInk);
            DrawTextW(dc, L"常用", -1, &tab, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
        } else if (i == kEmTabCount - 1) {
            HFONT font = CreateFontW(Px(15), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
            HGDIOBJ old = SelectObject(dc, font);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, kInk);
            DrawTextW(dc, L"我的", -1, &tab, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, old);
            DeleteObject(font);
        } else {
            DrawColorGlyph(dc, tab, kEmTabs[i], static_cast<float>(Px(22)));
        }
    }
    if (buffer) {
        BitBlt(screen, 0, 0, bufW, bufH, memdc, 0, 0, SRCCOPY);
        SelectObject(memdc, oldBuffer);
        DeleteObject(buffer);
    }
    if (memdc) DeleteDC(memdc);
    EndPaint(hwnd, &paint);
    return 0;
}

void HideEmojiPanel() {
    if (g_emWnd && IsWindowVisible(g_emWnd)) ShowWindow(g_emWnd, SW_HIDE);
    if (g_emHook) {
        UnhookWindowsHookEx(g_emHook);
        g_emHook = nullptr;
    }
}

void ToggleEmojiPanel() {
    if (g_emWnd && IsWindowVisible(g_emWnd)) HideEmojiPanel();
    else ShowEmojiPanel();
}

LRESULT CALLBACK EmojiKeyHook(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && g_emWnd && IsWindowVisible(g_emWnd) && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
        const auto *info = reinterpret_cast<KBDLLHOOKSTRUCT *>(lParam);
        const bool alt = info && (info->flags & LLKHF_ALTDOWN) != 0;
        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool win = ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        if (!alt && !ctrl && !win && info) {
            if (info->vkCode == VK_ESCAPE) {
                PostMessageW(g_emWnd, WM_APP + 7, 0, 0);
                return 1;
            }
            if (GetForegroundWindow() == g_emWnd) return CallNextHookEx(g_emHook, code, wParam, lParam);
            if (info->vkCode == VK_BACK) {
                PostMessageW(g_emWnd, WM_APP + 8, 0, 0);
                return 1;
            }
            if ((info->vkCode >= 'A' && info->vkCode <= 'Z') || (info->vkCode >= '0' && info->vkCode <= '9')) {
                wchar_t ch = static_cast<wchar_t>(info->vkCode);
                if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
                PostMessageW(g_emWnd, WM_APP + 9, ch, 0);
                return 1;
            }
        }
    }
    return CallNextHookEx(g_emHook, code, wParam, lParam);
}

void ShowEmojiPanel() {
    NoteTypeTarget();
    LoadStickers();
    g_stickersLoaded = true;
    UpdateDpi(g_x, g_y);
    const int width = Px(8) * 2 + 10 * Px(54);
    const int height = Px(44) + Px(8) + 6 * Px(54) + Px(48);
    if (!g_emWnd) {
        WNDCLASSW klass{};
        klass.lpfnWndProc = EmojiProc;
        klass.hInstance = GetModuleHandleW(nullptr);
        klass.hCursor = LoadCursor(nullptr, IDC_IBEAM);
        klass.lpszClassName = L"TRIME.Emoji";
        RegisterClassW(&klass);
        g_emWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.Emoji", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 80, 80, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        g_emEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, Px(22), Px(14), width - Px(90), Px(18), g_emWnd, (HMENU)1, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(g_emEdit, WM_SETFONT, (WPARAM)CreateFontW(-Px(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei"), TRUE);
        SendMessageW(g_emEdit, EM_SETCUEBANNER, TRUE, (LPARAM)L"搜索表情，如 笑 / xiao");
    }
    RECT anchor{};
    if (g_cand) GetWindowRect(g_cand, &anchor);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int x = anchor.left > 0 ? anchor.left : work.left + 24;
    int y = anchor.top > height + 12 ? anchor.top - height - 8 : anchor.bottom + 8;
    if (x + width > work.right - 8) x = work.right - width - 8;
    if (y + height > work.bottom - 8) y = work.bottom - height - 8;
    if (y < work.top + 8) y = work.top + 8;
    SetWindowPos(g_emWnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    PlaceEmojiSearch();
    SetWindowRgn(g_emWnd, CreateRoundRectRgn(0, 0, width + 1, height + 1, Px(18), Px(18)), TRUE);
    if (!g_emHook) g_emHook = SetWindowsHookExW(WH_KEYBOARD_LL, EmojiKeyHook, GetModuleHandleW(nullptr), 0);
    InvalidateRect(g_emWnd, nullptr, FALSE);
}

DWORD WINAPI AcceptThread(void *) {
    for (;;) {
        HANDLE pipe = CreateNamedPipeW(L"\\\\.\\pipe\\TRIME-RENDER", PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, PIPE_UNLIMITED_INSTANCES, 1 << 16, 1 << 16, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            Sleep(200);
            continue;
        }
        const BOOL connected = ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
        if (connected) {
            HANDLE th = CreateThread(nullptr, 0, ReadClient, pipe, 0, nullptr);
            if (th) CloseHandle(th);
            else {
                DisconnectNamedPipe(pipe);
                CloseHandle(pipe);
            }
        } else {
            CloseHandle(pipe);
        }
    }
}

struct GameState {
    HWND wnd = nullptr;
    HWND target = nullptr;
    SOCKET sock = INVALID_SOCKET;
    std::wstring text;
    std::wstring preedit;
    std::vector<std::wstring> items;
    bool wsa = false;
};

GameState g_game;

std::vector<std::wstring> JsonList(const std::string &json, const char *name) {
    std::vector<std::wstring> out;
    const size_t at = json.find(std::string("\"") + name + "\"");
    if (at == std::string::npos) return out;
    size_t i = json.find('[', at);
    if (i == std::string::npos) return out;
    ++i;
    while (i < json.size() && json[i] != ']') {
        if (json[i] == '"') {
            std::string word;
            for (++i; i < json.size() && json[i] != '"'; ++i) {
                if (json[i] == '\\' && i + 1 < json.size()) word.push_back(json[++i]);
                else word.push_back(json[i]);
            }
            if (!word.empty()) out.push_back(FromUtf8(word));
        }
        ++i;
    }
    return out;
}

bool GameBroker(const std::string &key) {
    if (!g_game.wsa) {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
        g_game.wsa = true;
    }
    if (g_game.sock == INVALID_SOCKET) {
        SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock == INVALID_SOCKET) return false;
        DWORD timeout = 400;
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
        setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(47321);
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        if (connect(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
            closesocket(sock);
            return false;
        }
        g_game.sock = sock;
    }
    const std::string line = std::string("{\"pid\":\"gamepad\",\"key\":\"") + key + "\"}\n";
    if (send(g_game.sock, line.data(), static_cast<int>(line.size()), 0) <= 0) {
        closesocket(g_game.sock);
        g_game.sock = INVALID_SOCKET;
        return false;
    }
    std::string response;
    char buffer[8192];
    while (response.find('\n') == std::string::npos && response.size() < 65536) {
        const int count = recv(g_game.sock, buffer, sizeof(buffer), 0);
        if (count <= 0) break;
        response.append(buffer, count);
    }
    if (response.find('\n') == std::string::npos) {
        closesocket(g_game.sock);
        g_game.sock = INVALID_SOCKET;
        return false;
    }
    const std::wstring commit = FromUtf8(Field(response, "commit"));
    if (!commit.empty()) g_game.text += commit;
    g_game.preedit = FromUtf8(Field(response, "preedit"));
    g_game.items = JsonList(response, "candidates");
    if (g_game.items.size() > 6) g_game.items.resize(6);
    if (g_game.wnd) InvalidateRect(g_game.wnd, nullptr, FALSE);
    return true;
}

void SendToTarget(HWND target, const std::wstring &text) {
    if (!target || !IsWindow(target) || text.empty()) return;
    const DWORD tid = GetWindowThreadProcessId(target, nullptr);
    const DWORD me = GetCurrentThreadId();
    const BOOL attached = tid && tid != me ? AttachThreadInput(me, tid, TRUE) : FALSE;
    SetForegroundWindow(target);
    SetFocus(target);
    if (attached) AttachThreadInput(me, tid, FALSE);
    Sleep(50);
    std::vector<INPUT> inputs;
    inputs.reserve(text.size() * 2);
    for (wchar_t ch : text) {
        if (inputs.size() > 400) break;
        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wScan = ch;
        down.ki.dwFlags = KEYEVENTF_UNICODE;
        INPUT up = down;
        up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(down);
        inputs.push_back(up);
    }
    if (!inputs.empty()) SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void HideGamePad() {
    if (g_game.wnd) ShowWindow(g_game.wnd, SW_HIDE);
}

void FinishGamePad() {
    if (!g_game.preedit.empty()) GameBroker("Space");
    const std::wstring text = g_game.text;
    const HWND target = g_game.target;
    g_game.text.clear();
    g_game.preedit.clear();
    g_game.items.clear();
    GameBroker("reset");
    HideGamePad();
    SendToTarget(target, text);
}

void CancelGamePad() {
    g_game.text.clear();
    g_game.preedit.clear();
    g_game.items.clear();
    GameBroker("reset");
    const HWND target = g_game.target;
    HideGamePad();
    if (target && IsWindow(target)) SetForegroundWindow(target);
}

void PaintGamePad(HWND hwnd) {
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(hwnd, &paint);
    RECT all{};
    GetClientRect(hwnd, &all);
    HBRUSH paper = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &all, paper);
    DeleteObject(paper);
    SetBkMode(dc, TRANSPARENT);
    HFONT bodyFont = CreateFontW(-Px(18), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HFONT hintFont = CreateFontW(-Px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei");
    HGDIOBJ old = SelectObject(dc, hintFont);
    SetTextColor(dc, RGB(120, 128, 124));
    RECT hint{Px(16), Px(8), all.right - Px(12), Px(28)};
    DrawTextW(dc, L"游戏输入    空格选字    回车送进游戏    Esc 取消", -1, &hint, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, bodyFont);
    std::wstring line = g_game.text;
    if (!g_game.preedit.empty()) {
        if (!line.empty()) line += L" ";
        line += g_game.preedit;
    }
    if (line.empty()) line = L"先打开游戏聊天框，再打拼音";
    SetTextColor(dc, g_game.text.empty() && g_game.preedit.empty() ? RGB(170, 176, 172) : kInk);
    RECT body{Px(16), Px(32), all.right - Px(12), Px(64)};
    DrawTextW(dc, line.c_str(), -1, &body, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, hintFont);
    int x = Px(16);
    for (int i = 0; i < static_cast<int>(g_game.items.size()); ++i) {
        std::wstring item = std::to_wstring(i + 1) + L" " + g_game.items[i];
        SIZE size{};
        GetTextExtentPoint32W(dc, item.c_str(), static_cast<int>(item.size()), &size);
        RECT chip{x, Px(72), x + size.cx + Px(16), Px(104)};
        if (i == 0) {
            PaintRound(dc, chip, Px(12), kGreen);
            SetTextColor(dc, RGB(255, 255, 255));
        } else {
            SetTextColor(dc, kGreen);
        }
        DrawTextW(dc, item.c_str(), -1, &chip, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        x = chip.right + Px(8);
    }
    SelectObject(dc, old);
    DeleteObject(bodyFont);
    DeleteObject(hintFont);
    EndPaint(hwnd, &paint);
}

LRESULT CALLBACK GameProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_PAINT) {
        PaintGamePad(hwnd);
        return 0;
    }
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_ESCAPE) { CancelGamePad(); return 0; }
        if (wParam == VK_RETURN) { FinishGamePad(); return 0; }
        if (wParam == VK_BACK) { GameBroker("Backspace"); return 0; }
        return 0;
    }
    if (msg == WM_CHAR) {
        wchar_t ch = static_cast<wchar_t>(wParam);
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'1' && ch <= L'9')) {
            GameBroker(std::string(1, static_cast<char>(ch)));
            return 0;
        }
        if (ch == L' ') { GameBroker("Space"); return 0; }
        if (ch == L',' || ch == L'.' || ch == L'?' || ch == L'!' || ch == L';' || ch == L':') {
            GameBroker(std::string(1, static_cast<char>(ch)));
            return 0;
        }
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void ShowGamePad(HWND target) {
    g_game.target = target && IsWindow(target) ? target : GetForegroundWindow();
    if (!g_game.wnd) {
        WNDCLASSW klass{};
        klass.lpfnWndProc = GameProc;
        klass.hInstance = GetModuleHandleW(nullptr);
        klass.hCursor = LoadCursor(nullptr, IDC_ARROW);
        klass.lpszClassName = L"TRIME.GamePad";
        RegisterClassW(&klass);
        g_game.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.GamePad", L"", WS_POPUP, 0, 0, 760, 120, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        ImmAssociateContext(g_game.wnd, nullptr);
    }
    HMONITOR monitor = MonitorFromWindow(g_game.target, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    RECT work{};
    if (monitor && GetMonitorInfoW(monitor, &info)) work = info.rcWork;
    else SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = 760;
    const int height = 120;
    const int x = work.left + (work.right - work.left - width) / 2;
    const int y = work.bottom - height - 48;
    SetWindowPos(g_game.wnd, HWND_TOPMOST, x, y, width, height, SWP_SHOWWINDOW);
    SetWindowRgn(g_game.wnd, CreateRoundRectRgn(0, 0, width + 1, height + 1, 28, 28), TRUE);
    SetForegroundWindow(g_game.wnd);
    SetFocus(g_game.wnd);
    g_game.text.clear();
    g_game.preedit.clear();
    g_game.items.clear();
    GameBroker("reset");
    InvalidateRect(g_game.wnd, nullptr, FALSE);
}

void ToggleGamePad() {
    if (g_game.wnd && IsWindowVisible(g_game.wnd)) {
        CancelGamePad();
        return;
    }
    HWND fg = GetForegroundWindow();
    wchar_t cls[32]{};
    if (fg) GetClassNameW(fg, cls, 32);
    if (wcsncmp(cls, L"TRIME.", 6) == 0) fg = g_game.target;
    ShowGamePad(fg);
}

}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    HANDLE existing = CreateMutexW(nullptr, FALSE, L"Local\\TRIME-RENDERER");
    if (existing && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(existing);
        return 0;
    }
    const HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW cand{};
    cand.lpfnWndProc = CandProc;
    cand.hInstance = instance;
    cand.hCursor = LoadCursor(nullptr, IDC_ARROW);
    cand.lpszClassName = L"TRIME.RenderCand";
    RegisterClassW(&cand);
    WNDCLASSW settings{};
    settings.lpfnWndProc = SettingsProc;
    settings.hInstance = instance;
    settings.hCursor = LoadCursor(nullptr, IDC_ARROW);
    settings.lpszClassName = L"TRIME.RenderSettings";
    RegisterClassW(&settings);
    WNDCLASSW tray{};
    tray.lpfnWndProc = TrayProc;
    tray.hInstance = instance;
    tray.lpszClassName = L"TRIME.Tray";
    RegisterClassW(&tray);
    g_tray = CreateWindowExW(0, L"TRIME.Tray", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, nullptr);
    if (g_tray) SetTimer(g_tray, 9, 400, nullptr);
    PinTrDefault();
    g_settings = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.RenderSettings", L"TR 设置", WS_POPUP, 200, 80, kSetW, kSetH, nullptr, nullptr, instance, nullptr);
    SetWindowRgn(g_settings, CreateRoundRectRgn(0, 0, kSetW + 1, kSetH + 1, 24, 24), TRUE);
    using SetDpi = HANDLE (WINAPI *)(HANDLE);
    auto setDpi = reinterpret_cast<SetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
    if (setDpi) g_aware = setDpi(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4))) != nullptr;
    g_cand = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"TRIME.RenderCand", L"", WS_POPUP, 0, 0, 280, 40, nullptr, nullptr, instance, nullptr);
    HANDLE accept = CreateThread(nullptr, 0, AcceptThread, nullptr, 0, nullptr);
    if (accept) CloseHandle(accept);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_LINE && msg.hwnd == g_cand) {
            auto *line = reinterpret_cast<std::string *>(msg.lParam);
            if (line) {
                HandleLine(*line);
                delete line;
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    HideEmojiPanel();
    HideModeIcon();
    ReleaseModeCache();
    if (SUCCEEDED(co)) CoUninitialize();
    if (existing) CloseHandle(existing);
    return 0;
}
