#include "service.h"

#include <InputScope.h>
#include <UIAutomation.h>
#include <mutex>
#include <stdlib.h>
#include <string>

CTextService *g_active = nullptr;

namespace {
bool g_wsa = false;
SOCKET g_sock = INVALID_SOCKET;
std::mutex g_brokerMutex;
bool WriteRender(const std::string &json);
void PublishTrayMode(bool shown, bool english);

// 全屏游戏在前台时，TR 一律不接管按键，保证游戏键位原样输出。
// 判断规则与 renderer.cpp 的 FullscreenGame 保持一致。
bool ForegroundIsGame() {
    HWND hwnd = GetForegroundWindow();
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

void SendGameText(const std::wstring &text) {
    if (text.empty()) return;
    std::vector<INPUT> inputs;
    inputs.reserve(text.size() * 2);
    for (wchar_t ch : text) {
        if (inputs.size() >= 480) break;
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

std::wstring Widen(const std::string &text) {
    if (text.empty()) return L"";
    int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(count, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &out[0], count);
    return out;
}

std::wstring ParseString(const std::string &json, size_t &index) {
    if (index >= json.size() || json[index] != '"') return L"";
    ++index;
    std::wstring out;
    while (index < json.size() && json[index] != '"') {
        if (json[index] == '\\' && index + 1 < json.size()) {
            ++index;
            if (json[index] == 'u' && index + 4 < json.size()) {
                int code = strtol(json.substr(index + 1, 4).c_str(), nullptr, 16);
                out.push_back(static_cast<wchar_t>(code));
                index += 5;
                continue;
            }
            out.push_back(json[index] == 'n' ? L'\n' : static_cast<wchar_t>(json[index]));
            ++index;
            continue;
        }
        unsigned char lead = static_cast<unsigned char>(json[index]);
        int length = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
        if (index + length > json.size()) length = 1;
        out += Widen(json.substr(index, length));
        index += length;
    }
    if (index < json.size() && json[index] == '"') ++index;
    return out;
}

std::wstring Field(const std::string &json, const char *key) {
    const std::string token = std::string("\"") + key + "\":";
    size_t pos = json.find(token);
    if (pos == std::string::npos) return L"";
    pos += token.size();
    while (pos < json.size() && json[pos] == ' ') ++pos;
    if (pos >= json.size() || json[pos] != '"') return L"";
    return ParseString(json, pos);
}

std::vector<std::wstring> StringList(const std::string &json, const char *key) {
    std::vector<std::wstring> items;
    const std::string token = std::string("\"") + key + "\":";
    size_t pos = json.find(token);
    if (pos == std::string::npos) return items;
    pos = json.find('[', pos);
    if (pos == std::string::npos) return items;
    ++pos;
    while (pos < json.size() && json[pos] != ']') {
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == ',')) ++pos;
        if (pos < json.size() && json[pos] == '"') items.push_back(ParseString(json, pos));
        else break;
    }
    return items;
}

int ReplaceCount(const std::string &json) {
    size_t pos = json.find("\"replace\":");
    if (pos == std::string::npos) return 0;
    return atoi(json.c_str() + pos + 10);
}

std::wstring ModuleDirectory() {
    wchar_t path[MAX_PATH]{};
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&ModuleDirectory), &module);
    GetModuleFileNameW(module, path, MAX_PATH);
    std::wstring full = path;
    size_t slash = full.find_last_of(L"\\/");
    return slash == std::wstring::npos ? full : full.substr(0, slash);
}

std::wstring FindBroker() {
    std::wstring dir = ModuleDirectory();
    for (int i = 0; i < 6; ++i) {
        std::wstring candidate = dir + L"\\ime\\broker\\broker.mjs";
        if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) return candidate;
        size_t slash = dir.find_last_of(L"\\/");
        if (slash == std::wstring::npos) break;
        dir = dir.substr(0, slash);
    }
    return L"";
}

std::string JsonQuote(const std::string &text) {
    std::string out = "\"";
    for (unsigned char ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        out.push_back(static_cast<char>(ch));
    }
    out.push_back('"');
    return out;
}

void CloseBroker() {
    if (g_sock != INVALID_SOCKET) {
        closesocket(g_sock);
        g_sock = INVALID_SOCKET;
    }
}

bool OpenBroker() {
    if (g_sock != INVALID_SOCKET) return true;
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sock == INVALID_SOCKET) return false;
    u_long nonblock = 1;
    ioctlsocket(sock, FIONBIO, &nonblock);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(47321);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
    int rc = connect(sock, reinterpret_cast<sockaddr *>(&address), sizeof(address));
    if (rc != 0) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) {
            closesocket(sock);
            return false;
        }
        fd_set writeSet;
        fd_set errSet;
        FD_ZERO(&writeSet);
        FD_ZERO(&errSet);
        FD_SET(sock, &writeSet);
        FD_SET(sock, &errSet);
        timeval tv{0, 150000};
        if (select(0, nullptr, &writeSet, &errSet, &tv) <= 0 || !FD_ISSET(sock, &writeSet)) {
            closesocket(sock);
            return false;
        }
        int err = 0;
        int errLen = sizeof(err);
        if (getsockopt(sock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&err), &errLen) != 0 || err != 0) {
            closesocket(sock);
            return false;
        }
    }
    nonblock = 0;
    ioctlsocket(sock, FIONBIO, &nonblock);
    DWORD timeout = 300;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char *>(&timeout), sizeof(timeout));
    BOOL nodelay = TRUE;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char *>(&nodelay), sizeof(nodelay));
    g_sock = sock;
    return true;
}

bool AskBroker(const std::string &key, EngineResult &result) {
    std::lock_guard<std::mutex> lock(g_brokerMutex);
    std::string line = std::string("{\"pid\":") + std::to_string(GetCurrentProcessId()) + ",\"key\":" + JsonQuote(key) + "}\n";
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!OpenBroker()) return false;
        if (send(g_sock, line.data(), static_cast<int>(line.size()), 0) <= 0) {
            CloseBroker();
            continue;
        }
        std::string response;
        char buffer[8192];
        while (response.find('\n') == std::string::npos && response.size() < 65536) {
            int count = recv(g_sock, buffer, sizeof(buffer), 0);
            if (count <= 0) break;
            response.append(buffer, count);
        }
        if (response.find('\n') == std::string::npos) {
            CloseBroker();
            continue;
        }
        result.commit = Field(response, "commit");
        result.preedit = Field(response, "preedit");
        result.candidates = StringList(response, "candidates");
        result.categories = StringList(response, "categories");
        result.replace = ReplaceCount(response);
        result.notice = Field(response, "notice");
        {
            const std::string token = "\"cursor\":";
            const size_t pos = response.find(token);
            result.cursor = pos == std::string::npos ? 0 : atoi(response.c_str() + pos + token.size());
        }
        {
            const std::string token = "\"grid\":";
            const size_t pos = response.find(token);
            result.grid = pos != std::string::npos && atoi(response.c_str() + pos + token.size()) != 0;
        }
        {
            std::wstring wide = Field(response, "spans");
            result.spans.assign(wide.begin(), wide.end());
        }
        result.ok = true;
        return true;
    }
    return false;
}
}

CTextService::CTextService() {
    DllAddRef();
}

CTextService::~CTextService() {
    if (_composition) _composition->Release();
    if (_compContext) _compContext->Release();
    if (_anchorDoc) _anchorDoc->Release();
    if (_thread) _thread->Release();
    if (g_active == this) {
        g_active = nullptr;
        UiSetHandler(nullptr);
    }
    DllRelease();
}

STDMETHODIMP CTextService::QueryInterface(REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == IID_ITfTextInputProcessor || riid == IID_ITfTextInputProcessorEx)
        *ppv = static_cast<ITfTextInputProcessorEx *>(this);
    else if (riid == IID_ITfThreadMgrEventSink)
        *ppv = static_cast<ITfThreadMgrEventSink *>(this);
    else if (riid == IID_ITfKeyEventSink)
        *ppv = static_cast<ITfKeyEventSink *>(this);
    else if (riid == IID_ITfCompositionSink)
        *ppv = static_cast<ITfCompositionSink *>(this);
    else if (riid == IID_ITfEditSession)
        *ppv = static_cast<ITfEditSession *>(this);
    else if (riid == IID_ITfCompartmentEventSink)
        *ppv = static_cast<ITfCompartmentEventSink *>(this);
    else
        return E_NOINTERFACE;
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) CTextService::AddRef() { return InterlockedIncrement(&_ref); }
STDMETHODIMP_(ULONG) CTextService::Release() {
    ULONG count = InterlockedDecrement(&_ref);
    if (count == 0) delete this;
    return count;
}

bool CTextService::EnsureBroker() {
    {
        std::lock_guard<std::mutex> lock(g_brokerMutex);
        if (!g_wsa) {
            WSADATA data;
            if (WSAStartup(MAKEWORD(2, 2), &data) == 0) g_wsa = true;
        }
    }
    EngineResult probe;
    if (AskBroker("ping", probe)) return true;
    HANDLE launchMutex = CreateMutexW(nullptr, FALSE, L"Local\\TRIME-BROKER-LAUNCH");
    const bool launching = !launchMutex || GetLastError() != ERROR_ALREADY_EXISTS;
    if (launching) {
        std::wstring broker = FindBroker();
        wchar_t node[MAX_PATH]{};
        if (!broker.empty() && SearchPathW(nullptr, L"node.exe", nullptr, MAX_PATH, node, nullptr)) {
            std::wstring root = broker;
            for (int i = 0; i < 3; ++i) {
                size_t slash = root.find_last_of(L"\\/");
                if (slash == std::wstring::npos) break;
                root = root.substr(0, slash);
            }
            std::wstring command = L"\"" + std::wstring(node) + L"\" --experimental-strip-types \"" + broker + L"\"";
            STARTUPINFOW startup{sizeof(startup)};
            startup.dwFlags = STARTF_USESHOWWINDOW;
            startup.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION process{};
            if (CreateProcessW(nullptr, &command[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, root.c_str(), &startup, &process)) {
                CloseHandle(process.hThread);
                CloseHandle(process.hProcess);
            }
        }
    }
    bool ready = false;
    for (int i = 0; i < 20; ++i) {
        Sleep(50);
        if (AskBroker("reset", probe)) {
            ready = true;
            break;
        }
    }
    if (launchMutex) CloseHandle(launchMutex);
    return ready;
}

STDMETHODIMP CTextService::Activate(ITfThreadMgr *ptim, TfClientId tid) {
    if (!ptim) return E_INVALIDARG;
    _thread = ptim;
    _thread->AddRef();
    _clientId = tid;
    g_active = this;
    UiSetHandler(this);
    EnsureBroker();
    StartRendererHost();

    ITfSource *source = nullptr;
    if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&source)))) {
        source->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink *>(this), &_threadCookie);
        source->Release();
    }
    ITfKeystrokeMgr *keys = nullptr;
    if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&keys)))) {
        if (SUCCEEDED(keys->AdviseKeyEventSink(_clientId, static_cast<ITfKeyEventSink *>(this), TRUE))) _keySink = true;
        keys->Release();
    }
    WatchInputMode();
    PublishInputMode();
    _traditional = false;
    ITfInputProcessorProfileMgr *profiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles))) && profiles) {
        TF_INPUTPROCESSORPROFILE profile{};
        if (SUCCEEDED(profiles->GetActiveProfile(GUID_TFCAT_TIP_KEYBOARD, &profile)))
            _traditional = IsEqualGUID(profile.guidProfile, GUID_TRIME_PROFILE_HANT) == TRUE;
        profiles->Release();
    }
    EngineResult mode;
    AskBroker(_traditional ? "hant" : "hans", mode);
    EngineResult settings;
    if (AskBroker("g:get", settings)) UiApplyGrammar(settings.preedit);
    UiShowBar();
    HKEY assembly = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\CTF\\Assemblies\\0x00000804\\{34745C63-B2F0-4784-8B67-5E12C8701A31}", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &assembly, nullptr) == ERROR_SUCCESS) {
        const wchar_t *clsid = L"{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}";
        const wchar_t *profile = L"{C2A91E70-51D4-4B88-A1E3-66F0D4C8A217}";
        RegSetValueExW(assembly, L"Default", 0, REG_SZ, reinterpret_cast<const BYTE *>(clsid), static_cast<DWORD>((wcslen(clsid) + 1) * sizeof(wchar_t)));
        RegSetValueExW(assembly, L"Profile", 0, REG_SZ, reinterpret_cast<const BYTE *>(profile), static_cast<DWORD>((wcslen(profile) + 1) * sizeof(wchar_t)));
        const DWORD layout = 0x08040804;
        RegSetValueExW(assembly, L"KeyboardLayout", 0, REG_DWORD, reinterpret_cast<const BYTE *>(&layout), sizeof(layout));
        RegCloseKey(assembly);
    }
    return S_OK;
}

STDMETHODIMP CTextService::ActivateEx(ITfThreadMgr *ptim, TfClientId tid, DWORD) {
    return Activate(ptim, tid);
}

STDMETHODIMP CTextService::Deactivate() {
    PublishTrayMode(false, _english);
    AskBroker("reset", _pending);
    UiClose();
    if (_keySink && _thread) {
        ITfKeystrokeMgr *keys = nullptr;
        if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&keys)))) {
            keys->UnadviseKeyEventSink(_clientId);
            keys->Release();
        }
        _keySink = false;
    }
    UnwatchInputMode();
    if (_threadCookie && _thread) {
        ITfSource *source = nullptr;
        if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&source)))) {
            source->UnadviseSink(_threadCookie);
            source->Release();
        }
        _threadCookie = 0;
    }
    if (_composition) {
        _composition->Release();
        _composition = nullptr;
    }
    if (_compContext) {
        _compContext->Release();
        _compContext = nullptr;
    }
    if (_anchorDoc) {
        _anchorDoc->Release();
        _anchorDoc = nullptr;
    }
    if (_thread) {
        _thread->Release();
        _thread = nullptr;
    }
    if (g_active == this) {
        g_active = nullptr;
        UiSetHandler(nullptr);
    }
    _composing = false;
    _picking = false;
    _grid = false;
    _vmode = false;
    _shiftOnly = false;
    _ctrlOnly = false;
    _textAreaOk = false;
    return S_OK;
}

STDMETHODIMP CTextService::OnInitDocumentMgr(ITfDocumentMgr *) { return S_OK; }
STDMETHODIMP CTextService::OnUninitDocumentMgr(ITfDocumentMgr *) { return S_OK; }
STDMETHODIMP CTextService::OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus) {
    const bool switched = pdimFocus != pdimPrevFocus;
    if (switched) {
        _shiftOnly = false;
        _ctrlOnly = false;
        _textAreaOk = false;
        _pwTick = 0;
        if (_vmode || _composing || _picking) {
            _vmode = false;
            _composing = false;
            _picking = false;
            _grid = false;
            _pending = {};
            _lastPreedit.clear();
            if (_composition) {
                _composition->Release();
                _composition = nullptr;
            }
            if (_compContext) {
                _compContext->Release();
                _compContext = nullptr;
            }
            EngineResult ignored;
            AskBroker("reset", ignored);
            UiHide();
        }
        // 别的程序里改过设置（中文标点、全角、简繁等），切过来时同步一次，工具栏图标才不会和实际不一致。
        if (pdimFocus) {
            EngineResult settings;
            if (AskBroker("g:get", settings)) UiApplyGrammar(settings.preedit);
        }
    } else {
        if (_vmode && (!pdimFocus || (_anchorDoc && pdimFocus != _anchorDoc))) {
            _vmode = false;
            UiHide();
        }
        _pwTick = 0;
    }
    if (pdimFocus) RememberDocument(pdimFocus);
    UiShowBar();
    UiFollowFocus(pdimFocus != nullptr);
    return S_OK;
}
STDMETHODIMP CTextService::OnPushContext(ITfContext *) { return S_OK; }
STDMETHODIMP CTextService::OnPopContext(ITfContext *) { return S_OK; }
STDMETHODIMP CTextService::OnSetFocus(BOOL foreground) {
    if (!foreground) {
        _shiftOnly = false;
        _ctrlOnly = false;
        if (!_composing && !_picking) RenderHide();
        PublishTrayMode(false, _english);
        return S_OK;
    }
    _shiftOnly = false;
    _ctrlOnly = false;
    if ((_composing || _picking) && !_pending.candidates.empty()) {
        UiShow(_pending.candidates, _pending.categories, CompositionArea(), _pending.cursor, _pending.spans);
    }
    PublishInputMode();
    return S_OK;
}
STDMETHODIMP CTextService::OnPreservedKey(ITfContext *, REFGUID, BOOL *eaten) {
    if (eaten) *eaten = FALSE;
    return S_OK;
}

void CTextService::PublishInputMode() {
    if (!_thread) return;
    _publishing = true;
    ITfCompartmentMgr *mgr = nullptr;
    if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&mgr))) && mgr) {
        auto put = [&](REFGUID id, LONG value) {
            ITfCompartment *compartment = nullptr;
            if (FAILED(mgr->GetCompartment(id, &compartment)) || !compartment) return;
            VARIANT var;
            VariantInit(&var);
            var.vt = VT_I4;
            var.lVal = value;
            compartment->SetValue(_clientId, &var);
            compartment->Release();
        };
        const LONG mode = _english ? TF_CONVERSIONMODE_ALPHANUMERIC : (TF_CONVERSIONMODE_NATIVE | TF_CONVERSIONMODE_SYMBOL);
        put(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, 1);
        put(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, mode);
        mgr->Release();
    }
    _publishing = false;
    PublishTrayMode(true, _english);
}

void CTextService::WatchInputMode() {
    if (!_thread || _modeCookie) return;
    ITfCompartmentMgr *mgr = nullptr;
    if (FAILED(_thread->QueryInterface(IID_PPV_ARGS(&mgr))) || !mgr) return;
    ITfCompartment *compartment = nullptr;
    if (SUCCEEDED(mgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &compartment)) && compartment) {
        ITfSource *source = nullptr;
        if (SUCCEEDED(compartment->QueryInterface(IID_PPV_ARGS(&source))) && source) {
            source->AdviseSink(IID_ITfCompartmentEventSink, static_cast<ITfCompartmentEventSink *>(this), &_modeCookie);
            source->Release();
        }
        compartment->Release();
    }
    mgr->Release();
}

void CTextService::UnwatchInputMode() {
    if (!_thread || !_modeCookie) return;
    ITfCompartmentMgr *mgr = nullptr;
    if (SUCCEEDED(_thread->QueryInterface(IID_PPV_ARGS(&mgr))) && mgr) {
        ITfCompartment *compartment = nullptr;
        if (SUCCEEDED(mgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &compartment)) && compartment) {
            ITfSource *source = nullptr;
            if (SUCCEEDED(compartment->QueryInterface(IID_PPV_ARGS(&source))) && source) {
                source->UnadviseSink(_modeCookie);
                source->Release();
            }
            compartment->Release();
        }
        mgr->Release();
    }
    _modeCookie = 0;
}

STDMETHODIMP CTextService::OnChange(REFGUID rguid) {
    if (_publishing || !_thread || rguid != GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION) return S_OK;
    ITfCompartmentMgr *mgr = nullptr;
    if (FAILED(_thread->QueryInterface(IID_PPV_ARGS(&mgr))) || !mgr) return S_OK;
    ITfCompartment *compartment = nullptr;
    if (SUCCEEDED(mgr->GetCompartment(rguid, &compartment)) && compartment) {
        VARIANT value;
        VariantInit(&value);
        if (SUCCEEDED(compartment->GetValue(&value)) && value.vt == VT_I4) {
            // 浏览器聚焦文字框时会清掉 NATIVE，那表示要半角，不是要切英文。
            // 只有外部把模式设回中文时，才从英文模式回来。
            const bool wantEnglish = (value.lVal & TF_CONVERSIONMODE_NATIVE) == 0;
            if (!wantEnglish && _english) ToggleEnglish();
        }
        VariantClear(&value);
        compartment->Release();
    }
    mgr->Release();
    return S_OK;
}

void CTextService::ToggleScript() {
    _english = false;
    _traditional = !_traditional;
    EngineResult mode;
    AskBroker(_traditional ? "hant" : "hans", mode);
    if (mode.preedit == L"hans" || mode.preedit == L"hant") _traditional = mode.preedit == L"hant";
    EngineResult result;
    if (AskBroker("refresh", result)) {
        ApplyResult(result);
        if (result.candidates.empty()) UiHide();
        else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    }
    UiShowBar();
    PublishInputMode();
}

const wchar_t *CTextService::ModeLabel() const {
    if (_english) return L"英文";
    if (_traditional) return L"繁体";
    return L"中文简体";
}

void CTextService::CycleMode() {
    const char *key = "mode:hant";
    if (_english) {
        _english = false;
        _traditional = false;
        key = "mode:hans";
    } else if (!_traditional) {
        _traditional = true;
        key = "mode:hant";
    } else {
        _english = true;
        key = "mode:en";
    }
    EngineResult result;
    if (!AskBroker(key, result)) {
        UiShowBar();
        PublishInputMode();
        return;
    }
    ApplyResult(result);
    ITfContext *context = nullptr;
    if (AcquireContext(&context)) {
        _context = context;
        HRESULT accepted = S_OK;
        context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        context->Release();
    }
    if (result.candidates.empty()) UiHide();
    else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    UiShowBar();
    PublishInputMode();
}

void CTextService::SetLanguage(int which) {
    const char *key = "mode:hans";
    _english = false;
    _traditional = false;
    if (which == 1) {
        _english = true;
        key = "mode:en";
    } else if (which == 2) {
        _traditional = true;
        key = "mode:hant";
    } else if (which == 3) {
        key = "scheme:wb";
    }
    EngineResult result;
    if (!AskBroker(key, result)) {
        UiShowBar();
        PublishInputMode();
        return;
    }
    ApplyResult(result);
    if (which == 3) UiSetScheme(true);
    else if (which != 1) UiSetScheme(false);
    ITfContext *context = nullptr;
    if (AcquireContext(&context)) {
        _context = context;
        HRESULT accepted = S_OK;
        context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        context->Release();
    }
    if (result.candidates.empty()) UiHide();
    else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    UiShowBar();
    PublishInputMode();
}

void CTextService::ToggleEnglish() {
    const bool commitRaw = !_english && _composing && !_lastPreedit.empty();
    std::wstring raw;
    if (commitRaw) {
        for (wchar_t ch : _lastPreedit) {
            if (ch != L'\'') raw.push_back(ch);
        }
    }
    _english = !_english;
    EngineResult ignored;
    AskBroker(_english ? "english" : "chinese", ignored);
    _pending = {};
    if (!raw.empty()) {
        _pending.commit = raw;
        _pending.ok = true;
    }
    _composing = false;
    _picking = false;
    _grid = false;
    _lastPreedit.clear();
    _lastWasDigit = false;
    ITfContext *context = nullptr;
    if (AcquireContext(&context)) {
        _context = context;
        HRESULT accepted = S_OK;
        context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        context->Release();
    }
    UiHide();
    UiShowBar();
    PublishInputMode();
}

void CTextService::InjectKey(const std::string &key) {
    if (key == "lang") {
        ToggleEnglish();
        return;
    }
    if (key == "settings") {
        UiToggleSettings();
        return;
    }
    if (key.rfind("size=", 0) == 0) {
        ToggleGrammarGroup(key);
        return;
    }
    if (key.rfind("g:", 0) == 0) {
        ToggleGrammarGroup(key.substr(2));
        return;
    }
    if (key == "up") {
        MoveCandidates(-1);
        return;
    }
    if (key == "down") {
        MoveCandidates(1);
        return;
    }
    if (key == "custom:reload") {
        EngineResult ignored;
        AskBroker("custom:reload", ignored);
        return;
    }
    if (key == "emoji") {
        UiShowEmoji();
        return;
    }
    if (key.rfind("em:", 0) == 0) {
        const std::string bytes = key.substr(3);
        if (!bytes.empty()) {
            const int count = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
            std::wstring text(count, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), static_cast<int>(bytes.size()), &text[0], count);
            CommitText(text);
        }
        return;
    }
    if (key == "-" || key == "=") {
        PageCandidates(key == "-" ? -1 : 1);
        return;
    }
    if (key.rfind("pick:", 0) == 0) {
        SelectCandidate(atoi(key.c_str() + 5));
        return;
    }
    if (key.rfind("phrase:", 0) == 0) {
        UiCommitSpoken(atoi(key.c_str() + 7));
        return;
    }
    if (key.rfind("hot:", 0) == 0) {
        UiToggleNamedHotkey(key.c_str() + 4);
        return;
    }
    if (key.rfind("bar:", 0) == 0) {
        UiToggleNamedBar(key.c_str() + 4);
        return;
    }
    if (key.size() == 1 && key[0] >= '1' && key[0] <= '9') {
        SelectCandidate(key[0] - '1');
    }
}

void CTextService::OpenSettings() {
    ShowSettingsMenu();
}

void CTextService::ShowSettingsMenu() {
    EngineResult result;
    if (AskBroker("g:get", result)) UiApplyGrammar(result.preedit);
    UiShowSettingsAtCursor();
}

void CTextService::ToggleGrammarGroup(const std::string &id) {
    EngineResult result;
    if (AskBroker(std::string("g:") + id, result)) UiApplyGrammar(result.preedit);
}

bool IsShiftKey(WPARAM wParam) {
    return wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT;
}

bool PasswordWindow(HWND hwnd) {
    for (int depth = 0; hwnd && depth < 6; ++depth, hwnd = GetParent(hwnd)) {
        if (GetWindowLongW(hwnd, GWL_STYLE) & ES_PASSWORD) return true;
        wchar_t cls[80]{};
        GetClassNameW(hwnd, cls, 80);
        if (wcscmp(cls, L"Edit") == 0 || wcsstr(cls, L"RichEdit") || wcsstr(cls, L"RICHEDIT")) {
            if (SendMessageW(hwnd, EM_GETPASSWORDCHAR, 0, 0) != 0) return true;
        }
    }
    return false;
}

bool DirectScope(int scope) {
    switch (scope) {
    case IS_PASSWORD:
    case IS_ALPHANUMERIC_PIN:
    case IS_ALPHANUMERIC_PIN_SET:
        return true;
    default:
        return false;
    }
}

bool VariantHasPassword(const VARIANT &var) {
    auto number = [](int scope) { return DirectScope(scope); };
    if (var.vt == VT_I4 || var.vt == VT_UI4 || var.vt == VT_INT) return number(var.lVal);
    if ((var.vt == (VT_ARRAY | VT_I4) || var.vt == (VT_ARRAY | VT_UI4) || var.vt == (VT_ARRAY | VT_INT)) && var.parray) {
        LONG lower = 0;
        LONG upper = -1;
        if (FAILED(SafeArrayGetLBound(var.parray, 1, &lower)) || FAILED(SafeArrayGetUBound(var.parray, 1, &upper))) return false;
        for (LONG index = lower; index <= upper; ++index) {
            int scope = 0;
            if (SUCCEEDED(SafeArrayGetElement(var.parray, &index, &scope)) && number(scope)) return true;
        }
        return false;
    }
    if (var.vt == VT_UNKNOWN && var.punkVal) {
        ITfInputScope *scope = nullptr;
        if (FAILED(var.punkVal->QueryInterface(IID_PPV_ARGS(&scope))) || !scope) return false;
        InputScope *list = nullptr;
        UINT count = 0;
        bool found = false;
        if (SUCCEEDED(scope->GetInputScopes(&list, &count)) && list) {
            for (UINT index = 0; index < count; ++index) if (DirectScope(list[index])) found = true;
            CoTaskMemFree(list);
        }
        scope->Release();
        return found;
    }
    return false;
}

bool PasswordUia() {
    thread_local IUIAutomation *automation = nullptr;
    thread_local bool ready = false;
    if (!ready) {
        ready = true;
        CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation));
    }
    if (!automation) return false;
    IUIAutomationElement *element = nullptr;
    if (FAILED(automation->GetFocusedElement(&element)) || !element) return false;
    VARIANT value;
    VariantInit(&value);
    const HRESULT hr = element->GetCurrentPropertyValue(UIA_IsPasswordPropertyId, &value);
    element->Release();
    const bool password = SUCCEEDED(hr) && value.vt == VT_BOOL && value.boolVal == VARIANT_TRUE;
    VariantClear(&value);
    return password;
}

class PasswordScopeSession : public ITfEditSession {
public:
    explicit PasswordScopeSession(ITfContext *pic) : _pic(pic) {}
    bool password = false;
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ITfEditSession) {
            *ppv = static_cast<ITfEditSession *>(this);
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        if (!_pic) return S_OK;
        ITfProperty *prop = nullptr;
        static const GUID kInputScope = {0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}};
        if (FAILED(_pic->GetProperty(kInputScope, &prop)) || !prop) return S_OK;
        TF_SELECTION sel{};
        ULONG fetched = 0;
        if (SUCCEEDED(_pic->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) && fetched && sel.range) {
            VARIANT value;
            VariantInit(&value);
            if (SUCCEEDED(prop->GetValue(ec, sel.range, &value))) {
                password = VariantHasPassword(value);
                VariantClear(&value);
            }
            sel.range->Release();
        }
        prop->Release();
        return S_OK;
    }

private:
    ITfContext *_pic;
};

bool UpperCaseLetter(WPARAM wParam) {
    if (wParam < 'A' || wParam > 'Z') return false;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) return false;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) return false;
    if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) return false;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
    return shift != caps;
}

bool DirectPrintable(WPARAM wParam) {
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) return false;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) return false;
    if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) return false;
    if (wParam == VK_SPACE || wParam == VK_DECIMAL) return true;
    if (wParam >= '0' && wParam <= '9') return true;
    if (wParam >= 'A' && wParam <= 'Z') return true;
    if (wParam >= VK_NUMPAD0 && wParam <= VK_DIVIDE) return true;
    return wParam == VK_OEM_1 || wParam == VK_OEM_2 || wParam == VK_OEM_3 || wParam == VK_OEM_4
        || wParam == VK_OEM_5 || wParam == VK_OEM_6 || wParam == VK_OEM_7 || wParam == VK_OEM_MINUS
        || wParam == VK_OEM_PLUS || wParam == VK_OEM_COMMA || wParam == VK_OEM_PERIOD;
}

bool CTextService::DirectField(ITfContext *pic, bool allowUia) {
    HWND hwnd = GetFocus();
    const DWORD now = GetTickCount();
    const bool sameFocus = pic == _pwPic && hwnd == _pwHwnd;
    if (sameFocus && !allowUia) return _pwValue;
    if (sameFocus && now - _pwTick < 400) return _pwValue;
    if (!sameFocus) _pwTries = 0;
    _pwPic = pic;
    _pwHwnd = hwnd;
    _pwTick = now;
    if (PasswordWindow(hwnd)) {
        _pwValue = true;
        return true;
    }
    bool scope = false;
    if (pic && _clientId) {
        PasswordScopeSession session(pic);
        HRESULT accepted = S_OK;
        if (SUCCEEDED(pic->RequestEditSession(_clientId, &session, TF_ES_SYNC | TF_ES_READ, &accepted)) && SUCCEEDED(accepted)) scope = session.password;
    }
    if (scope) {
        _pwValue = true;
        return true;
    }
    // 浏览器密码框经常比按键晚一拍才标成密码。普通文字框不要沿用上一次的结果：
    // Chrome 整页共用一个窗口，离开密码框后必须重新判断，否则后面一直出英文。
    if (allowUia && _pwTries < 2) {
        _pwTries += 1;
        _pwValue = PasswordUia();
        return _pwValue;
    }
    _pwValue = false;
    return false;
}

void CTextService::ClearForDirect(ITfContext *pic) {
    if (!_composing && !_picking && !_vmode) return;
    _vmode = false;
    EngineResult ignored;
    AskBroker("reset", ignored);
    _pending = {};
    _composing = false;
    _picking = false;
    _grid = false;
    if (pic) RequestEdit(pic);
    UiHide();
}

wchar_t ReadDirectChar(WPARAM wParam, LPARAM lParam) {
    if (wParam < VK_SPACE || wParam == VK_BACK || wParam == VK_RETURN || wParam == VK_TAB || wParam == VK_ESCAPE || wParam == VK_DELETE) return 0;
    if (wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT || wParam == VK_CONTROL || wParam == VK_MENU || wParam == VK_CAPITAL) return 0;
    if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN || wParam == VK_HOME || wParam == VK_END) return 0;
    BYTE state[256]{};
    if (!GetKeyboardState(state)) return 0;
    wchar_t text[8]{};
    const UINT scan = lParam ? static_cast<UINT>((lParam >> 16) & 0xff) : MapVirtualKeyW(static_cast<UINT>(wParam), MAPVK_VK_TO_VSC);
    const int count = ToUnicode(static_cast<UINT>(wParam), scan, state, text, 8, 0x4);
    if (count != 1 || text[0] < 32 || text[0] == 127) return 0;
    return text[0];
}

bool CTextService::CommitDirectChar(ITfContext *pic, WPARAM wParam, LPARAM lParam) {
    std::wstring raw;
    if ((_composing || _picking) && !_lastPreedit.empty()) {
        for (wchar_t ch : _lastPreedit) {
            if (ch != L'\'') raw.push_back(ch);
        }
    }
    const wchar_t ch = ReadDirectChar(wParam, lParam);
    ClearForDirect(pic);
    if (!raw.empty()) CommitText(raw);
    if (!ch) return false;
    CommitText(std::wstring(1, ch));
    return true;
}

bool CTextService::WantKey(WPARAM wParam) const {
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) return false;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) return false;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) return false;
    if (wParam >= 'A' && wParam <= 'Z') {
        if (!_english && !_vmode && UpperCaseLetter(wParam)) return _composing || _picking;
        return true;
    }
    if (!_composing && !_picking) {
        if (!_english && UiCnPunct()) {
            const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
            if (!shift && (wParam == VK_OEM_COMMA || wParam == VK_OEM_PERIOD)) return !_lastWasDigit;
            if (wParam == VK_OEM_1) return true;
            if (shift && (wParam == VK_OEM_2 || wParam == '1')) return true;
        }
        return false;
    }
    if (wParam == VK_OEM_2) return true;
    if (wParam == '0') return true;
    if (wParam == VK_SPACE || wParam == VK_RETURN || wParam == VK_BACK || wParam == VK_ESCAPE) return true;
    if (wParam == VK_DECIMAL && (GetKeyState(VK_NUMLOCK) & 1)) return true;
    if (wParam >= '1' && wParam <= '9') return true;
    if (wParam == VK_PRIOR || wParam == VK_NEXT) return true;
    return wParam == VK_OEM_COMMA || wParam == VK_OEM_PERIOD || wParam == VK_OEM_1 || wParam == VK_OEM_2;
}

void CTextService::NoteModifiers(WPARAM wParam, LPARAM lParam) {
    const bool repeat = (lParam & 0x40000000) != 0;
    if (IsShiftKey(wParam)) {
        const bool extra = ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        if (extra) _shiftOnly = false;
        else if (!_shiftOnly && !repeat && Hotkey("shift")) {
            _shiftOnly = true;
            _shiftTick = GetTickCount();
        }
    } else if (wParam != VK_CONTROL) {
        _shiftOnly = false;
    }
    if (wParam == VK_CONTROL) {
        const bool extra = ((GetAsyncKeyState(VK_SHIFT) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        if (extra) _ctrlOnly = false;
        else if (!_ctrlOnly && !repeat) {
            _ctrlOnly = true;
            _ctrlRight = (lParam & 0x01000000) != 0;
            _ctrlTick = GetTickCount();
        }
    } else {
        _ctrlOnly = false;
    }
}

bool CTextService::CtrlTap() const {
    if (!_ctrlOnly) return false;
    const DWORD held = GetTickCount() - _ctrlTick;
    const bool mouse = (GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000;
    if (held >= 400 || mouse) return false;
    if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) || (GetAsyncKeyState(VK_MENU) & 0x8000)) return false;
    if (Hotkey("sidectrl") && _composing) return true;
    return Hotkey("ctrl") && !_composing && !_picking && !_vmode;
}

bool CTextService::WillEat(WPARAM wParam) const {
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const bool win = ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
    if (win || alt) return false;
    if (_vmode) {
        if (ctrl || shift) return false;
        if (wParam == VK_ESCAPE || wParam == VK_BACK || wParam == VK_SPACE || wParam == VK_RETURN) return true;
        if (wParam >= '1' && wParam <= '9') return true;
        if (wParam == 'V') return true;
        if (wParam == VK_OEM_MINUS || wParam == VK_OEM_PLUS || wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN || wParam == VK_OEM_4 || wParam == VK_OEM_6) return true;
        return false;
    }
    if (ctrl && !shift && wParam == VK_OEM_PERIOD && Hotkey("punct")) return true;
    if (ctrl && shift && wParam == 'F' && Hotkey("script")) return true;
    if (!ctrl && shift && wParam == VK_SPACE && Hotkey("width")) return true;
    if (!ctrl && (_composing || _picking)) {
        if (wParam == VK_DOWN || wParam == VK_UP) return true;
        if (!shift && Hotkey("minus") && (wParam == VK_OEM_MINUS || wParam == VK_OEM_PLUS)) return true;
        if (!shift && Hotkey("bracket") && (wParam == VK_OEM_4 || wParam == VK_OEM_6)) return true;
        if (!shift && Hotkey("comma") && (wParam == VK_OEM_COMMA || wParam == VK_OEM_PERIOD)) return true;
        if (!shift && Hotkey("semi") && (wParam == VK_OEM_1 || wParam == VK_OEM_7)) return true;
        if (Hotkey("tab") && wParam == VK_TAB) return true;
        if (_grid && (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN)) return true;
    }
    if (ctrl) return false;
    if (wParam == VK_OEM_MINUS || wParam == VK_OEM_PLUS || wParam == VK_OEM_4 || wParam == VK_OEM_6 || wParam == VK_OEM_7 || wParam == VK_TAB) return false;
    return WantKey(wParam);
}

void CTextService::ExitVMode() {
    _vmode = false;
}

void CTextService::OpenVChoice(int index) {
    _vmode = false;
    UiHide();
    if (index <= 0) UiShowClipboard();
    else if (index == 1) UiShowSymbols();
    else UiShowEmoji();
}

bool LatinComposition(const std::wstring &text) {
    if (text.empty()) return false;
    for (wchar_t ch : text) {
        if (ch == L'\'') continue;
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9')) continue;
        if (ch == L'.' || ch == L'@' || ch == L':' || ch == L'/' || ch == L'-' || ch == L'_') continue;
        return false;
    }
    return true;
}

bool CTextService::HandleShortcut(ITfContext *pic, WPARAM wParam) {
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const bool win = ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
    if (win || alt) return false;
    if (_vmode) {
        if (ctrl || shift) {
            _vmode = false;
            UiHideSymbols();
            UiHide();
            return false;
        }
        if (wParam == VK_ESCAPE || wParam == VK_BACK || wParam == 'V') {
            _vmode = false;
            UiHideSymbols();
            return true;
        }
        if (wParam >= '1' && wParam <= '9') {
            UiSymbolPick(static_cast<int>(wParam - '1'));
            return true;
        }
        if (wParam == VK_SPACE || wParam == VK_RETURN) {
            UiSymbolCommitActive();
            return true;
        }
        if (wParam == VK_LEFT) { UiSymbolMove(-1, 0); return true; }
        if (wParam == VK_RIGHT) { UiSymbolMove(1, 0); return true; }
        if (wParam == VK_UP) { UiSymbolMove(0, -1); return true; }
        if (wParam == VK_DOWN) { UiSymbolMove(0, 1); return true; }
        if (wParam == VK_OEM_MINUS || wParam == VK_OEM_4) {
            UiSymbolShift(-1);
            return true;
        }
        if (wParam == VK_OEM_PLUS || wParam == VK_OEM_6) {
            UiSymbolShift(1);
            return true;
        }
        return true;
    }
    if (ctrl && !shift && wParam == VK_OEM_PERIOD && Hotkey("punct")) {
        ToggleGrammarGroup("cnPunct");
        return true;
    }
    if (ctrl && shift && wParam == 'F' && Hotkey("script")) {
        ToggleScript();
        return true;
    }
    if (!ctrl && shift && wParam == VK_SPACE && Hotkey("width")) {
        ToggleGrammarGroup("fullWidth");
        return true;
    }
    if (!ctrl && (_composing || _picking)) {
        if (!shift && Hotkey("minus") && wParam == VK_OEM_MINUS) { PageCandidates(-1); return true; }
        if (!shift && Hotkey("minus") && wParam == VK_OEM_PLUS) { PageCandidates(1); return true; }
        if (!shift && Hotkey("bracket") && wParam == VK_OEM_4) { PageCandidates(-1); return true; }
        if (!shift && Hotkey("bracket") && wParam == VK_OEM_6) { PageCandidates(1); return true; }
        if (!shift && Hotkey("comma") && wParam == VK_OEM_COMMA && !LatinComposition(_lastPreedit)) { PageCandidates(-1); return true; }
        if (!shift && Hotkey("comma") && wParam == VK_OEM_PERIOD && !LatinComposition(_lastPreedit)) { PageCandidates(1); return true; }
        if (!shift && Hotkey("semi") && wParam == VK_OEM_1) { SelectCandidate(1); return true; }
        if (!shift && Hotkey("semi") && wParam == VK_OEM_7) { SelectCandidate(2); return true; }
        if (Hotkey("tab") && wParam == VK_TAB) { PageCandidates(shift ? -1 : 1); return true; }
        if (wParam == VK_DOWN) {
            if (_grid) { ShowBrokerKey("down"); return true; }
            MoveCandidates(1);
            return true;
        }
        if (wParam == VK_UP) {
            if (_grid) { ShowBrokerKey("up"); return true; }
            MoveCandidates(-1);
            return true;
        }
        if (_grid && wParam == VK_LEFT) { ShowBrokerKey("left"); return true; }
        if (_grid && wParam == VK_RIGHT) { ShowBrokerKey("right"); return true; }
    }
    return false;
}

bool CTextService::KeyName(WPARAM wParam, std::string &name) const {
    if (wParam >= 'A' && wParam <= 'Z') {
        char letter = static_cast<char>(wParam);
        if (!_english || !(GetAsyncKeyState(VK_SHIFT) & 0x8000)) letter = static_cast<char>(towlower(static_cast<wint_t>(wParam)));
        name.assign(1, letter);
        return true;
    }
    if (wParam == VK_SPACE) { name = "Space"; return true; }
    if (wParam == VK_RETURN) { name = "Enter"; return true; }
    if (wParam == VK_BACK) { name = "Backspace"; return true; }
    if (wParam == VK_ESCAPE) { name = "Escape"; return true; }
    if (wParam == VK_OEM_MINUS) { name = "-"; return true; }
    if (wParam == VK_OEM_PLUS) { name = "="; return true; }
    if (wParam == VK_PRIOR) { name = "PageUp"; return true; }
    if (wParam == VK_NEXT) { name = "PageDown"; return true; }
  if (wParam >= '0' && wParam <= '9') {
        if ((GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) {
            BYTE state[256]{};
            GetKeyboardState(state);
            wchar_t text[4]{};
            const int count = ToUnicode(static_cast<UINT>(wParam), 0, state, text, 4, 0x4);
            if (count == 1) {
                char utf8[8]{};
                const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, 1, utf8, 8, nullptr, nullptr);
                if (bytes > 0) {
                    name.assign(utf8, bytes);
                    return true;
                }
            }
        }
        name.assign(1, static_cast<char>(wParam));
        return true;
    }
    if (wParam == VK_OEM_PERIOD || (wParam == VK_DECIMAL && (GetKeyState(VK_NUMLOCK) & 1))) { name = "."; return true; }
    if (wParam == VK_OEM_2) { name = (GetAsyncKeyState(VK_SHIFT) & 0x8000) ? "?" : "/"; return true; }
    if (wParam == VK_OEM_1 && (GetAsyncKeyState(VK_SHIFT) & 0x8000)) { name = ":"; return true; }
    BYTE state[256]{};
    GetKeyboardState(state);
    wchar_t text[4]{};
    int count = ToUnicode(static_cast<UINT>(wParam), 0, state, text, 4, 0x4);
    if (count == 1) {
        char utf8[8]{};
        int bytes = WideCharToMultiByte(CP_UTF8, 0, text, 1, utf8, 8, nullptr, nullptr);
        if (bytes > 0) {
            name.assign(utf8, bytes);
            return true;
        }
    }
    return false;
}

void CTextService::ApplyResult(const EngineResult &result) {
    _pending = result;
    _composing = !result.preedit.empty();
    _picking = !result.candidates.empty();
    _grid = result.grid || result.candidates.size() > 9;
    _lastPreedit = result.preedit;
}

void CTextService::RememberDocument(ITfDocumentMgr *document) {
    HWND focus = GetFocus();
    if (focus) _lastHwnd = focus;
    if (!document || document == _anchorDoc) return;
    document->AddRef();
    if (_anchorDoc) _anchorDoc->Release();
    _anchorDoc = document;
}

bool CTextService::AcquireContext(ITfContext **context) {
    *context = nullptr;
    ITfDocumentMgr *document = nullptr;
    if (_thread && SUCCEEDED(_thread->GetFocus(&document)) && document) {
        RememberDocument(document);
    } else if (_anchorDoc) {
        document = _anchorDoc;
        document->AddRef();
    }
    if (!document) return false;
    HRESULT hr = document->GetTop(context);
    document->Release();
    return SUCCEEDED(hr) && *context;
}

bool CTextService::CommitFallback(const std::wstring &text) {
    HWND hwnd = _lastHwnd ? _lastHwnd : GetFocus();
    if (!hwnd || text.empty() || text.size() > 8) return false;
    wchar_t title[240]{};
    GetWindowTextW(GetAncestor(hwnd, GA_ROOT), title, 240);
    if (wcsstr(title, L"流放之路")) return false;
    wchar_t cls[80]{};
    GetClassNameW(hwnd, cls, 80);
    if (wcscmp(cls, L"Edit") == 0 || wcsstr(cls, L"RichEdit") != nullptr) {
        SendMessageW(hwnd, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(text.c_str()));
        return true;
    }
    SetFocus(hwnd);
    INPUT inputs[16]{};
    UINT count = 0;
    for (wchar_t ch : text) {
        if (count + 2 > 16) break;
        inputs[count].type = INPUT_KEYBOARD;
        inputs[count].ki.wScan = ch;
        inputs[count].ki.dwFlags = KEYEVENTF_UNICODE;
        inputs[count + 1] = inputs[count];
        inputs[count + 1].ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        count += 2;
    }
    return SendInput(count, inputs, sizeof(INPUT)) == count;
}

bool CTextService::CharRows() const {
    if (_vmode || !_picking) return false;
    if (_english) return true;
    if (_lastPreedit.find(L'\'') != std::wstring::npos) return false;
    return !_lastPreedit.empty() && _lastPreedit.size() <= 6;
}

void CTextService::ShowBrokerKey(const std::string &key) {
    ITfContext *context = nullptr;
    if (!AcquireContext(&context)) return;
    EngineResult result;
    if (AskBroker(key, result)) {
        ApplyResult(result);
        _context = context;
        HRESULT accepted = S_OK;
        HRESULT hr = context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        if (FAILED(hr) || FAILED(accepted)) {
            if (!result.commit.empty()) CommitFallback(result.commit);
        }
        if (result.candidates.empty()) UiHide();
        else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    }
    context->Release();
}

void CTextService::MoveCandidates(int delta) {
    if (_vmode) return;
    if (delta > 0 && !_grid && CharRows()) {
        _grid = true;
        ShowBrokerKey("grid");
        return;
    }
    if (delta < 0 && _grid) {
        _grid = false;
        ShowBrokerKey("ungrid");
        return;
    }
    PageCandidates(delta);
}

void CTextService::PageCandidates(int delta) {
    if (_vmode) return;
    ShowBrokerKey(delta < 0 ? "-" : "=");
}

void CTextService::SelectCandidate(int index) {
    if (_vmode) {
        OpenVChoice(index);
        return;
    }
    if (index < 0 || index > 35) return;
    if (index > 8) {
        ITfContext *context = nullptr;
        if (!AcquireContext(&context)) return;
        EngineResult result;
        if (AskBroker(std::string("pick:") + std::to_string(index), result)) {
            _grid = false;
            ApplyResult(result);
            _context = context;
            HRESULT accepted = S_OK;
            HRESULT hr = context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
            _context = nullptr;
            FlushGameSend();
            if (FAILED(hr) || FAILED(accepted)) {
                if (!result.commit.empty()) CommitFallback(result.commit);
            }
            if (result.candidates.empty()) UiHide();
            else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
        }
        context->Release();
        return;
    }
    ITfContext *context = nullptr;
    if (!AcquireContext(&context)) return;
    EngineResult result;
    if (AskBroker(std::to_string(index + 1), result)) {
        ApplyResult(result);
        _context = context;
        HRESULT accepted = S_OK;
        HRESULT hr = context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        if (FAILED(hr) || FAILED(accepted)) {
            if (!result.commit.empty()) CommitFallback(result.commit);
        }
        if (result.candidates.empty()) UiHide();
        else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    }
    context->Release();
}

void CTextService::CommitText(const std::wstring &text) {
    if (text.empty()) return;
    ITfContext *context = nullptr;
    bool edited = false;
    if (AcquireContext(&context)) {
        EngineResult ignored;
        AskBroker("reset", ignored);
        _pending = {};
        _pending.commit = text;
        _pending.ok = true;
        _composing = false;
        _context = context;
        HRESULT accepted = S_OK;
        HRESULT hr = context->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &accepted);
        _context = nullptr;
        FlushGameSend();
        edited = SUCCEEDED(hr) && SUCCEEDED(accepted);
        context->Release();
    }
    if (!edited) CommitFallback(text);
    UiHide();
    UiShowBar();
}

STDMETHODIMP CTextService::OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *eaten) {
    NoteModifiers(wParam, lParam);
    if (DirectField(pic)) {
        _shiftOnly = false;
        _ctrlOnly = false;
        _lastWasDigit = false;
        if (eaten) *eaten = DirectPrintable(wParam) ? TRUE : FALSE;
        return S_OK;
    }
    bool eat = WillEat(wParam);
    if (_vmode && !eat) {
        _vmode = false;
        UiHide();
        eat = WillEat(wParam);
    }
    const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    if (!eat && !_composing && !_picking && ((!shift && wParam >= '0' && wParam <= '9') || (wParam >= VK_NUMPAD0 && wParam <= VK_NUMPAD9))) {
        _lastWasDigit = true;
    } else if (!IsShiftKey(wParam)) {
        _lastWasDigit = false;
    }
    if (eaten) *eaten = eat ? TRUE : FALSE;
    return S_OK;
}
STDMETHODIMP CTextService::OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM, BOOL *eaten) {
    if (DirectField(pic, false)) {
        _shiftOnly = false;
        _ctrlOnly = false;
        if (eaten) *eaten = FALSE;
        return S_OK;
    }
    if (IsShiftKey(wParam) && _shiftOnly) {
        const DWORD held = GetTickCount() - _shiftTick;
        const bool mouse = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
        _shiftOnly = false;
        if (held < 500 && !mouse && !(GetAsyncKeyState(VK_CONTROL) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
            _vmode = false;
            ToggleEnglish();
        }
        if (eaten) *eaten = FALSE;
        return S_OK;
    }
    if (wParam == VK_CONTROL && _ctrlOnly) {
        const bool side = Hotkey("sidectrl") && _composing;
        const bool lang = Hotkey("ctrl") && !_composing && !_picking && !_vmode;
        if (CtrlTap()) {
            if (side) {
                if (eaten) *eaten = TRUE;
                return S_OK;
            }
            if (lang) {
                _ctrlOnly = false;
                ToggleEnglish();
                if (eaten) *eaten = FALSE;
                return S_OK;
            }
        }
        _ctrlOnly = false;
        if (eaten) *eaten = FALSE;
        return S_OK;
    }
    if (eaten) *eaten = WillEat(wParam) ? TRUE : FALSE;
    return S_OK;
}
STDMETHODIMP CTextService::OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM, BOOL *eaten) {
    if (DirectField(pic, false)) {
        _shiftOnly = false;
        _ctrlOnly = false;
        if (eaten) *eaten = FALSE;
        return S_OK;
    }
    if (wParam == VK_CONTROL && _ctrlOnly) {
        const DWORD held = GetTickCount() - _ctrlTick;
        const bool mouse = ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) | GetAsyncKeyState(VK_MBUTTON)) & 0x8000) != 0;
        const bool side = Hotkey("sidectrl") && _composing;
        const bool right = _ctrlRight;
        _ctrlOnly = false;
        if (held < 400 && !mouse && !(GetAsyncKeyState(VK_SHIFT) & 0x8000) && !(GetAsyncKeyState(VK_MENU) & 0x8000)) {
            if (side) {
                SelectCandidate(right ? 2 : 1);
                if (eaten) *eaten = TRUE;
                return S_OK;
            }
        }
    }
    _shiftOnly = false;
    if (eaten) *eaten = WillEat(wParam) ? TRUE : FALSE;
    return S_OK;
}

STDMETHODIMP CTextService::OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *eaten) {
    NoteModifiers(wParam, lParam);
    if (DirectField(pic)) {
        _shiftOnly = false;
        _ctrlOnly = false;
        if (CommitDirectChar(pic, wParam, lParam)) {
            if (eaten) *eaten = TRUE;
            return S_OK;
        }
        if (eaten) *eaten = FALSE;
        return S_OK;
    }
    if (eaten) *eaten = FALSE;
    if (!_english && !_vmode && UpperCaseLetter(wParam)) {
        _shiftOnly = false;
        if (_composing || _picking) {
            std::wstring raw;
            for (wchar_t ch : _lastPreedit) {
                if (ch != L'\'') raw.push_back(ch);
            }
            raw.push_back(static_cast<wchar_t>(wParam));
            ClearForDirect(pic);
            CommitText(raw);
            if (eaten) *eaten = TRUE;
            return S_OK;
        }
        return S_OK;
    }
    if (wParam >= 'A' && wParam <= 'Z') {
        const bool modifier = ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU) | GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        if (modifier) return S_OK;
    }
    if (!pic || !WillEat(wParam)) return S_OK;
    if (HandleShortcut(pic, wParam)) {
        if (eaten) *eaten = TRUE;
        return S_OK;
    }
    HWND focus = GetFocus();
    if (focus) _lastHwnd = focus;
    std::string name;
    if (!KeyName(wParam, name)) return S_OK;
        if (name == "Space" && _composing) {
        const int choice = UiCandidateChoice();
        if (choice > 8) name = std::string("pick:") + std::to_string(choice);
        else if (choice > 0) name = std::to_string(choice + 1);
    }
    if (name.size() == 1 && name[0] >= 'a' && name[0] <= 'z') _grid = false;
    if (!EnsureBroker()) return S_OK;
    EngineResult result;
    if (!AskBroker(name, result)) return S_OK;
    ApplyResult(result);
    RequestEdit(pic);
    if (result.candidates.empty()) UiHide();
    else UiShow(result.candidates, result.categories, CompositionArea(), result.cursor, result.spans);
    if (result.notice.rfind(L"vcmd:", 0) == 0) {
        const std::wstring id = result.notice.substr(5);
        if (id == L"clip") UiShowClipboard();
        else if (id == L"symbol") UiShowSymbols();
        else if (id == L"emoji") UiShowEmoji();
        else if (id == L"settings" || id == L"phrase") UiShowSettingsAtCursor();
        else if (id == L"calc") UiShowNotice(L"在 v 后面输入算式，例如 v1+2", CompositionArea());
    } else if (!result.notice.empty()) UiShowNotice(result.notice, CompositionArea());
    if (eaten) *eaten = TRUE;
    return S_OK;
}

void CTextService::RequestEdit(ITfContext *pic) {
    _context = pic;
    HRESULT session = S_OK;
    pic->RequestEditSession(_clientId, static_cast<ITfEditSession *>(this), TF_ES_SYNC | TF_ES_READWRITE, &session);
    _context = nullptr;
    FlushGameSend();
}

void CTextService::FlushGameSend() {
    if (_gameSend.empty()) return;
    std::wstring text;
    text.swap(_gameSend);
    SendGameText(text);
}

HRESULT CTextService::StartComposition(TfEditCookie ec, ITfContext *pic, const std::wstring &text) {
    ITfInsertAtSelection *insert = nullptr;
    HRESULT hr = pic->QueryInterface(IID_PPV_ARGS(&insert));
    if (FAILED(hr)) return hr;
    ITfRange *range = nullptr;
    hr = insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range);
    insert->Release();
    if (FAILED(hr) || !range) return hr;
    ITfContextComposition *composer = nullptr;
    hr = pic->QueryInterface(IID_PPV_ARGS(&composer));
    if (SUCCEEDED(hr)) {
        hr = composer->StartComposition(ec, range, static_cast<ITfCompositionSink *>(this), &_composition);
        composer->Release();
    }
    range->Release();
    if (FAILED(hr) || !_composition) return hr;
    if (_compContext) _compContext->Release();
    _compContext = pic;
    if (_compContext) _compContext->AddRef();
    return SetCompositionText(ec, text);
}

HRESULT CTextService::SetCompositionText(TfEditCookie ec, const std::wstring &text) {
    if (!_composition) return E_FAIL;
    ITfRange *range = nullptr;
    HRESULT hr = _composition->GetRange(&range);
    if (FAILED(hr) || !range) return hr;
    hr = range->SetText(ec, 0, text.c_str(), static_cast<LONG>(text.size()));
    range->Release();
    return hr;
}

HRESULT CTextService::ClearComposition(TfEditCookie ec) {
    if (!_composition) return S_OK;
    HRESULT hr = S_OK;
    if (_compContext == _context) {
        SetCompositionText(ec, L"");
        _ownEnd = true;
        hr = _composition->EndComposition(ec);
        _ownEnd = false;
    }
    _composition->Release();
    _composition = nullptr;
    if (_compContext) {
        _compContext->Release();
        _compContext = nullptr;
    }
    return hr;
}

HRESULT CTextService::InsertText(TfEditCookie ec, ITfContext *pic, const std::wstring &text) {
    ITfInsertAtSelection *insert = nullptr;
    HRESULT hr = pic->QueryInterface(IID_PPV_ARGS(&insert));
    if (FAILED(hr)) return hr;
    ITfRange *range = nullptr;
    hr = insert->InsertTextAtSelection(ec, 0, text.c_str(), static_cast<LONG>(text.size()), &range);
    insert->Release();
    if (range) range->Release();
    return hr;
}

HRESULT CTextService::ReplaceBeforeCaret(TfEditCookie ec, ITfContext *pic, int count, const std::wstring &text) {
    ITfInsertAtSelection *insert = nullptr;
    HRESULT hr = pic->QueryInterface(IID_PPV_ARGS(&insert));
    if (FAILED(hr)) return hr;
    ITfRange *range = nullptr;
    hr = insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range);
    insert->Release();
    if (FAILED(hr) || !range) return hr;
    LONG moved = 0;
    range->ShiftStart(ec, -count, &moved, nullptr);
    hr = range->SetText(ec, TF_ST_CORRECTION, text.c_str(), static_cast<LONG>(text.size()));
    range->Release();
    return hr;
}

STDMETHODIMP CTextService::DoEditSession(TfEditCookie ec) {
    if (!_context) return E_UNEXPECTED;
    if (_composition && _compContext != _context) {
        _composition->Release();
        _composition = nullptr;
        if (_compContext) {
            _compContext->Release();
            _compContext = nullptr;
        }
    }
    const bool hasCommit = !_pending.commit.empty();
    const bool hasPreedit = !_pending.preedit.empty();
    if (ForegroundIsGame()) {
        if (hasCommit) _gameSend += _pending.commit;
        if (_composition) {
            _ownEnd = true;
            if (_compContext == _context) _composition->EndComposition(ec);
            _ownEnd = false;
            _composition->Release();
            _composition = nullptr;
            if (_compContext) {
                _compContext->Release();
                _compContext = nullptr;
            }
        }
        return S_OK;
    }
    if (_pending.replace > 0 && hasCommit) {
        ClearComposition(ec);
        return ReplaceBeforeCaret(ec, _context, _pending.replace, _pending.commit);
    }
    if (hasCommit) {
        ClearComposition(ec);
        InsertText(ec, _context, _pending.commit);
    }
    if (hasPreedit) {
        if (!_composition) StartComposition(ec, _context, _pending.preedit);
        else SetCompositionText(ec, _pending.preedit);
        ReadCompositionRect(ec);
    } else if (!hasCommit) {
        ClearComposition(ec);
    }
    if (!hasPreedit) ReadCaretRect(ec);
    return S_OK;
}

bool CTextService::StoreTextRect(RECT rc) {
    int height = rc.bottom - rc.top;
    const int width = rc.right - rc.left;
    if (height > 0 && height < 8) {
        rc.bottom = rc.top + 28;
        height = 28;
    }
    if (rc.left <= 4 && rc.top <= 4) return false;
    if (width < 0 || width > 900 || height < 8 || height > 160) return false;
    _textArea = rc;
    _textAreaOk = true;
    return true;
}

void CTextService::ReadCompositionRect(TfEditCookie ec) {
    if (!_composition || !_context) return;
    ITfRange *range = nullptr;
    if (FAILED(_composition->GetRange(&range)) || !range) return;
    ITfContextView *view = nullptr;
    if (FAILED(_context->GetActiveView(&view)) || !view) {
        range->Release();
        return;
    }
    RECT text{};
    BOOL clipped = FALSE;
    const bool haveText = SUCCEEDED(view->GetTextExt(ec, range, &text, &clipped));
    view->Release();
    range->Release();
    RECT caret = text;
    bool haveCaret = false;
    ITfInsertAtSelection *insert = nullptr;
    if (SUCCEEDED(_context->QueryInterface(IID_PPV_ARGS(&insert))) && insert) {
        ITfRange *caretRange = nullptr;
        if (SUCCEEDED(insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &caretRange)) && caretRange) {
            ITfContextView *caretView = nullptr;
            if (SUCCEEDED(_context->GetActiveView(&caretView)) && caretView) {
                RECT rc{};
                BOOL caretClipped = FALSE;
                if (SUCCEEDED(caretView->GetTextExt(ec, caretRange, &rc, &caretClipped))) {
                    caret = rc;
                    haveCaret = true;
                }
                caretView->Release();
            }
            caretRange->Release();
        }
        insert->Release();
    }
    if (!haveText && !haveCaret) return;
    RECT use = haveText ? text : caret;
    if (haveText && haveCaret) {
        const int caretX = caret.right > caret.left ? caret.right : caret.left;
        if (caretX >= text.left - 2 && caretX <= text.right + 12) use.right = caretX;
    }
    StoreTextRect(use);
}

void CTextService::ReadCaretRect(TfEditCookie ec) {
    if (!_context) return;
    ITfInsertAtSelection *insert = nullptr;
    if (FAILED(_context->QueryInterface(IID_PPV_ARGS(&insert))) || !insert) return;
    ITfRange *range = nullptr;
    const HRESULT hr = insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range);
    insert->Release();
    if (FAILED(hr) || !range) return;
    ITfContextView *view = nullptr;
    if (FAILED(_context->GetActiveView(&view)) || !view) {
        range->Release();
        return;
    }
    RECT rc{};
    BOOL clipped = FALSE;
    if (SUCCEEDED(view->GetTextExt(ec, range, &rc, &clipped))) StoreTextRect(rc);
    view->Release();
    range->Release();
}

RECT CTextService::CompositionArea() const {
    if (_textAreaOk) return _textArea;
    RECT area{};
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    if (GetGUIThreadInfo(GetCurrentThreadId(), &info) && info.hwndCaret) {
        area = info.rcCaret;
        MapWindowPoints(info.hwndCaret, HWND_DESKTOP, reinterpret_cast<POINT *>(&area), 2);
        if (area.bottom <= area.top) area.bottom = area.top + 30;
        return area;
    }
    POINT pt{};
    HWND focus = _lastHwnd ? _lastHwnd : GetFocus();
    if (!(focus && GetCaretPos(&pt) && ClientToScreen(focus, &pt))) GetCursorPos(&pt);
    area.left = pt.x;
    area.top = pt.y;
    area.right = pt.x + 2;
    area.bottom = pt.y + 32;
    return area;
}

STDMETHODIMP CTextService::OnCompositionTerminated(TfEditCookie, ITfComposition *composition) {
    if (_ownEnd) return S_OK;
    if (_composition && _composition == composition) {
        _composition->Release();
        _composition = nullptr;
        if (_compContext) {
            _compContext->Release();
            _compContext = nullptr;
        }
    }
    _composing = false;
    _picking = false;
    _grid = false;
    UiHide();
    EngineResult ignored;
    AskBroker("reset", ignored);
    return S_OK;
}

namespace {
constexpr UINT WM_TR_CLICK = WM_APP + 41;
HWND g_bridge = nullptr;
HANDLE g_renderPipe = INVALID_HANDLE_VALUE;
std::mutex g_renderMutex;
bool g_hostStarted = false;

std::wstring HostModuleDir() {
    wchar_t path[MAX_PATH]{};
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&HostModuleDir), &module);
    GetModuleFileNameW(module, path, MAX_PATH);
    std::wstring dir = path;
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) dir.resize(slash);
    return dir;
}

std::string HostUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(count, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), &out[0], count, nullptr, nullptr);
    return out;
}

std::string HostQuote(const std::string &text) {
    std::string out = "\"";
    for (unsigned char ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        if (ch == '\n' || ch == '\r') continue;
        out.push_back(static_cast<char>(ch));
    }
    out.push_back('"');
    return out;
}

LRESULT CALLBACK BridgeProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_TR_CLICK) {
        auto *key = reinterpret_cast<std::string *>(lParam);
        if (g_active && key) g_active->InjectKey(*key);
        delete key;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EnsureBridge() {
    if (g_bridge) return;
    WNDCLASSW cls{};
    cls.lpfnWndProc = BridgeProc;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"TRIME.Bridge";
    RegisterClassW(&cls);
    g_bridge = CreateWindowW(L"TRIME.Bridge", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr);
}

DWORD WINAPI ClickThread(void *) {
    wchar_t name[96]{};
    swprintf_s(name, L"\\\\.\\pipe\\TRIME-CLICK-%lu", GetCurrentProcessId());
    for (;;) {
        HANDLE pipe = CreateNamedPipeW(name, PIPE_ACCESS_INBOUND, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            Sleep(200);
            continue;
        }
        const BOOL connected = ConnectNamedPipe(pipe, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED;
        if (connected) {
            std::string data;
            char buffer[1024];
            DWORD count = 0;
            while (ReadFile(pipe, buffer, sizeof(buffer), &count, nullptr) && count > 0) data.append(buffer, count);
            size_t at = 0;
            while (at < data.size()) {
                const size_t end = data.find('\n', at);
                const std::string line = data.substr(at, end == std::string::npos ? std::string::npos : end - at);
                at = end == std::string::npos ? data.size() : end + 1;
                const size_t keyAt = line.find("\"key\"");
                if (keyAt == std::string::npos || !g_bridge) continue;
                const size_t quote = line.find('"', line.find(':', keyAt) + 1);
                if (quote == std::string::npos) continue;
                std::string key;
                for (size_t i = quote + 1; i < line.size() && line[i] != '"'; ++i) {
                    if (line[i] == '\\' && i + 1 < line.size()) key.push_back(line[++i]);
                    else key.push_back(line[i]);
                }
                if (!key.empty() && g_bridge && IsWindow(g_bridge)) {
                    auto *payload = new std::string(key);
                    if (!PostMessageW(g_bridge, WM_TR_CLICK, 0, reinterpret_cast<LPARAM>(payload))) {
                        delete payload;
                    }
                }
            }
        }
        DisconnectNamedPipe(pipe);
        CloseHandle(pipe);
    }
}

void LaunchRenderer() {
    const std::wstring exe = HostModuleDir() + L"\\trime_renderer.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + exe + L"\"";
    if (!CreateProcessW(nullptr, &command[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, HostModuleDir().c_str(), &startup, &process)) return;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

bool EnsureRenderPipe() {
    if (g_renderPipe != INVALID_HANDLE_VALUE) return true;
    for (int attempt = 0; attempt < 8; ++attempt) {
        HANDLE pipe = CreateFileW(L"\\\\.\\pipe\\TRIME-RENDER", GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            g_renderPipe = pipe;
            return true;
        }
        if (attempt == 0) LaunchRenderer();
        Sleep(40);
    }
    return false;
}

void PublishTrayMode(bool shown, bool english) {
    const std::string mode = shown ? (english ? "en" : "zh") : "off";
    WriteRender(std::string("{\"cmd\":\"mode\",\"pid\":") + std::to_string(GetCurrentProcessId()) + ",\"mode\":\"" + mode + "\"}");
}

bool WriteRender(const std::string &json) {
    std::lock_guard<std::mutex> lock(g_renderMutex);
    const std::string line = json + "\n";
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (!EnsureRenderPipe()) return false;
        DWORD wrote = 0;
        if (WriteFile(g_renderPipe, line.data(), static_cast<DWORD>(line.size()), &wrote, nullptr) && wrote == line.size()) return true;
        CloseHandle(g_renderPipe);
        g_renderPipe = INVALID_HANDLE_VALUE;
    }
    return false;
}
}

bool ReadGuiCaret(HWND foreground, RECT &area) {
    GUITHREADINFO info{};
    info.cbSize = sizeof(info);
    const DWORD threadId = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
    if (!GetGUIThreadInfo(threadId, &info) && !GetGUIThreadInfo(GetCurrentThreadId(), &info)) return false;
    if (!info.hwndCaret) return false;
    area = info.rcCaret;
    MapWindowPoints(info.hwndCaret, HWND_DESKTOP, reinterpret_cast<POINT *>(&area), 2);
    if (area.bottom <= area.top) area.bottom = area.top + 28;
    if (area.right <= area.left) area.right = area.left + 12;
    return true;
}

void StartRendererHost() {
    if (g_hostStarted) return;
    g_hostStarted = true;
    DllPinModule();
    EnsureBridge();
    HANDLE thread = CreateThread(nullptr, 0, ClickThread, nullptr, 0, nullptr);
    if (thread) CloseHandle(thread);
    LaunchRenderer();
}

bool g_renderShown = false;

bool RenderCandidates(const std::vector<std::wstring> &words, const RECT &area, int fontSize, int cursor, const std::string &spans) {
    if (words.empty()) return false;
    if (fontSize < 0) fontSize = 0;
    if (fontSize > 0 && fontSize < 12) fontSize = 12;
    if (fontSize > 32) fontSize = 32;
    POINT origin{area.left + 2, area.top > 0 ? (area.top + area.bottom) / 2 : area.bottom};
    HWND host = WindowFromPoint(origin);
    if (!host) host = GetForegroundWindow();
    if (host) {
        HWND root = GetAncestor(host, GA_ROOT);
        if (root) host = root;
    }
    if (host) {
        wchar_t cls[32]{};
        GetClassNameW(host, cls, 32);
        if (wcsncmp(cls, L"TRIME.", 6) == 0) host = GetForegroundWindow();
    }
    RECT placed = area;
    RECT gui{};
    if (ReadGuiCaret(host ? host : GetForegroundWindow(), gui)) {
        const int dy = gui.bottom - area.bottom;
        if (dy > 60 || dy < -60 || area.bottom <= 0) placed = gui;
    }
    using ConvertPoint = BOOL (WINAPI *)(HWND, LPPOINT);
    auto convert = reinterpret_cast<ConvertPoint>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "LogicalToPhysicalPointForPerMonitorDPI"));
    POINT anchor{placed.left, placed.bottom};
    POINT rightEdge{placed.right > placed.left ? placed.right : placed.left + 8, placed.bottom};
    POINT topEdge{placed.left, placed.top > 0 ? placed.top : placed.bottom - 28};
    if (convert && host) {
        convert(host, &anchor);
        convert(host, &rightEdge);
        convert(host, &topEdge);
    }
    std::string json = std::string("{\"cmd\":\"show\",\"pid\":") + std::to_string(GetCurrentProcessId()) + ",\"hwnd\":" + std::to_string(reinterpret_cast<uintptr_t>(host)) + ",\"x\":" + std::to_string(anchor.x) + ",\"y\":" + std::to_string(anchor.y) + ",\"r\":" + std::to_string(rightEdge.x) + ",\"t\":" + std::to_string(topEdge.y) + ",\"size\":" + std::to_string(fontSize) + ",\"cursor\":" + std::to_string(cursor) + ",\"spans\":\"" + spans + "\",\"items\":[";
    for (size_t i = 0; i < words.size() && i < 36; ++i) {
        if (i) json.push_back(',');
        json += HostQuote(HostUtf8(words[i]));
    }
    json += "]}";
    if (!WriteRender(json)) return false;
    g_renderShown = true;
    return true;
}

void RenderHide() {
    if (!g_renderShown) return;
    g_renderShown = false;
    WriteRender(std::string("{\"cmd\":\"hide\",\"pid\":") + std::to_string(GetCurrentProcessId()) + "}");
}

bool RenderSettings(int fontSize) {
    if (fontSize < 12) fontSize = 12;
    if (fontSize > 32) fontSize = 32;
    return WriteRender(std::string("{\"cmd\":\"settings\",\"pid\":") + std::to_string(GetCurrentProcessId()) + ",\"size\":" + std::to_string(fontSize) + ",\"state\":\"" + UiSettingsState() + "\"}");
}
