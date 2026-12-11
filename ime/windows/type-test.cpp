#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

HWND g_edit = nullptr;
int g_stage = 0;

void Tap(BYTE vk) {
    keybd_event(vk, 0, 0, 0);
    keybd_event(vk, 0, KEYEVENTF_KEYUP, 0);
}

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_edit = CreateWindowExW(0, L"RICHEDIT50W", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 8, 8, 460, 28, hwnd, nullptr, nullptr, nullptr);
        return 0;
    case WM_TIMER:
        if (g_stage == 0) {
            g_stage = 1;
            SetForegroundWindow(hwnd);
            SetFocus(g_edit);
            wchar_t title[128]{};
            GetWindowTextW(GetForegroundWindow(), title, 128);
            if (wcscmp(title, L"TR-TYPE-TEST") != 0) {
                FILE *file = nullptr;
                _wfopen_s(&file, L"D:\\TR\\ime-type-result.txt", L"w, ccs=UTF-8");
                if (file) {
                    fwprintf(file, L"skipped foreground=%s\r\n", title);
                    fclose(file);
                }
                PostQuitMessage(0);
                return 0;
            }
            const BYTE keys[] = {'N', 'I', 'H', 'A', 'O', VK_SPACE};
            for (BYTE key : keys) {
                Tap(key);
                Sleep(40);
            }
            SetTimer(hwnd, 1, 400, nullptr);
        } else {
            wchar_t text[256]{};
            GetWindowTextW(g_edit, text, 256);
            HWND cand = FindWindowW(L"TRIME.Candidates", nullptr);
            FILE *file = nullptr;
            _wfopen_s(&file, L"D:\\TR\\ime-type-result.txt", L"w, ccs=UTF-8");
            if (file) {
                wchar_t title[128]{};
            HWND foreground = GetForegroundWindow();
            GetWindowTextW(foreground, title, 128);
            fwprintf(file, L"text=%s\r\ncandidate=%s\r\nforeground=%s\r\n", text, cand ? L"yes" : L"no", title);
                fclose(file);
            }
            PostQuitMessage(0);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    LoadLibraryW(L"Msftedit.dll");
    WNDCLASSW cls{};
    cls.lpfnWndProc = Proc;
    cls.hInstance = instance;
    cls.lpszClassName = L"TRIME.TypeTest";
    RegisterClassW(&cls);
    HWND hwnd = CreateWindowExW(0, cls.lpszClassName, L"TR-TYPE-TEST", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 200, 520, 160, nullptr, nullptr, instance, nullptr);
    SetTimer(hwnd, 1, 600, nullptr);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
