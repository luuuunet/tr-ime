#include "service.h"

#include <string>

namespace {
HMODULE g_module = nullptr;
LONG g_locks = 0;

class Factory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return 2; }
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID riid, void **ppv) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        CTextService *service = new CTextService();
        HRESULT hr = service->QueryInterface(riid, ppv);
        service->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_locks);
        else InterlockedDecrement(&g_locks);
        return S_OK;
    }
};

Factory g_factory;

std::wstring ModulePath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(g_module, path, MAX_PATH);
    return path;
}

void LogHr(const wchar_t *step, HRESULT hr) {
    wchar_t line[160];
    wsprintfW(line, L"%s 0x%08X\r\n", step, static_cast<unsigned>(hr));
    wchar_t temp[MAX_PATH]{};
    DWORD len = GetTempPathW(MAX_PATH, temp);
    if (!len || len >= MAX_PATH) return;
    std::wstring logPath = std::wstring(temp) + L"trime-reg.log";
    HANDLE file = CreateFileW(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, line, static_cast<DWORD>(wcslen(line) * sizeof(wchar_t)), &written, nullptr);
    CloseHandle(file);
}

HRESULT RegisterProfile(BOOL enable) {
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ITfInputProcessorProfiles *profiles = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles));
    LogHr(L"CoCreate", hr);
    if (FAILED(hr)) {
        if (SUCCEEDED(co)) CoUninitialize();
        return hr;
    }
    const LANGID lang = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    const std::wstring path = ModulePath();
    const wchar_t *name = L"TR";
    if (enable) {
        hr = profiles->Register(CLSID_TRIME);
        LogHr(L"Register", hr);
        HRESULT added = profiles->AddLanguageProfile(
            CLSID_TRIME,
            lang,
            GUID_TRIME_PROFILE,
            name,
            static_cast<ULONG>(wcslen(name)),
            path.c_str(),
            static_cast<ULONG>(path.size()),
            0);
        LogHr(L"AddLanguageProfile", added);
        if (FAILED(hr) && SUCCEEDED(added)) hr = added;
        const LANGID traditional = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL);
        HRESULT removed = profiles->RemoveLanguageProfile(CLSID_TRIME, traditional, GUID_TRIME_PROFILE_HANT);
        LogHr(L"RemoveTraditionalProfile", removed);
        ITfCategoryMgr *categories = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&categories)))) {
            categories->RegisterCategory(CLSID_TRIME, GUID_TFCAT_TIP_KEYBOARD, CLSID_TRIME);
            categories->RegisterCategory(CLSID_TRIME, GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT, CLSID_TRIME);
            categories->RegisterCategory(CLSID_TRIME, GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT, CLSID_TRIME);
            categories->Release();
        }
        HRESULT enabled = profiles->EnableLanguageProfile(CLSID_TRIME, lang, GUID_TRIME_PROFILE, TRUE);
        LogHr(L"Enable", enabled);
    } else {
        profiles->EnableLanguageProfile(CLSID_TRIME, lang, GUID_TRIME_PROFILE, FALSE);
        profiles->Unregister(CLSID_TRIME);
        ITfCategoryMgr *categories = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&categories)))) {
            categories->UnregisterCategory(CLSID_TRIME, GUID_TFCAT_TIP_KEYBOARD, CLSID_TRIME);
            categories->UnregisterCategory(CLSID_TRIME, GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT, CLSID_TRIME);
            categories->UnregisterCategory(CLSID_TRIME, GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT, CLSID_TRIME);
            categories->Release();
        }
    }
    profiles->Release();
    if (SUCCEEDED(co)) CoUninitialize();
    return hr;
}

void RegisterComServer(BOOL install) {
    const std::wstring key = L"CLSID\\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}";
    if (!install) {
        RegDeleteTreeW(HKEY_CLASSES_ROOT, (key + L"\\InProcServer32").c_str());
        RegDeleteKeyW(HKEY_CLASSES_ROOT, key.c_str());
        return;
    }
    HKEY handle = nullptr;
    LONG created = RegCreateKeyExW(HKEY_CLASSES_ROOT, (key + L"\\InProcServer32").c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &handle, nullptr);
    LogHr(L"RegCreate", HRESULT_FROM_WIN32(created));
    if (!handle) return;
    const std::wstring path = ModulePath();
    RegSetValueExW(handle, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE *>(path.c_str()), static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t)));
    const wchar_t *model = L"Apartment";
    RegSetValueExW(handle, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE *>(model), static_cast<DWORD>((wcslen(model) + 1) * sizeof(wchar_t)));
    RegCloseKey(handle);
}
}

void DllAddRef() {
    InterlockedIncrement(&g_locks);
}

void DllRelease() {
    InterlockedDecrement(&g_locks);
}

void DllPinModule() {
    static LONG pinned = 0;
    if (InterlockedCompareExchange(&pinned, 1, 0) != 0) return;
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                       reinterpret_cast<LPCWSTR>(&DllPinModule), &self);
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID clsid, REFIID riid, void **ppv) {
    if (clsid != CLSID_TRIME) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

extern "C" HRESULT __stdcall DllCanUnloadNow() {
    return g_locks == 0 ? S_OK : S_FALSE;
}

extern "C" HRESULT __stdcall DllRegisterServer() {
    RegisterComServer(TRUE);
    return RegisterProfile(TRUE);
}

extern "C" HRESULT __stdcall DllUnregisterServer() {
    RegisterProfile(FALSE);
    RegisterComServer(FALSE);
    return S_OK;
}
