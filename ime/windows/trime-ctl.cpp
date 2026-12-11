#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <msctf.h>
#include <stdio.h>

#include "guids.h"

int wmain(int argc, wchar_t **argv) {
    const bool activate = !(argc > 1 && wcscmp(argv[1], L"off") == 0);
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) return 1;
    ITfInputProcessorProfileMgr *manager = nullptr;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager));
    if (FAILED(hr)) {
        CoUninitialize();
        return 2;
    }
    const LANGID lang = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
    if (activate) {
        hr = manager->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, lang, CLSID_TRIME, GUID_TRIME_PROFILE, nullptr, TF_IPPMF_FORSESSION | TF_IPPMF_ENABLEPROFILE | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
    } else {
        hr = manager->DeactivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, lang, CLSID_TRIME, GUID_TRIME_PROFILE, nullptr, 0);
    }
    manager->Release();
    CoUninitialize();
    wprintf(L"%s %s\n", activate ? L"on" : L"off", SUCCEEDED(hr) ? L"ok" : L"failed");
    return SUCCEEDED(hr) ? 0 : 3;
}
