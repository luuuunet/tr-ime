#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <msctf.h>

#include <string>
#include <vector>

#include "guids.h"

struct EngineResult {
    std::wstring commit;
    std::wstring preedit;
    std::vector<std::wstring> candidates;
    std::vector<std::wstring> categories;
    int replace = 0;
    std::wstring notice;
    int cursor = 0;
    bool grid = false;
    std::string spans;
    bool ok = false;
};

class CTextService : public ITfTextInputProcessorEx,
                     public ITfThreadMgrEventSink,
                     public ITfKeyEventSink,
                     public ITfCompositionSink,
                     public ITfEditSession,
                     public ITfCompartmentEventSink {
public:
    CTextService();
    ~CTextService();

    STDMETHODIMP QueryInterface(REFIID riid, void **ppv);
    STDMETHODIMP_(ULONG) AddRef();
    STDMETHODIMP_(ULONG) Release();

    STDMETHODIMP Activate(ITfThreadMgr *ptim, TfClientId tid);
    STDMETHODIMP Deactivate();
    STDMETHODIMP ActivateEx(ITfThreadMgr *ptim, TfClientId tid, DWORD dwFlags);

    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr *pdim);
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr *pdim);
    STDMETHODIMP OnSetFocus(ITfDocumentMgr *pdimFocus, ITfDocumentMgr *pdimPrevFocus);
    STDMETHODIMP OnPushContext(ITfContext *pic);
    STDMETHODIMP OnPopContext(ITfContext *pic);

    STDMETHODIMP OnSetFocus(BOOL fForeground);
    STDMETHODIMP OnTestKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten);
    STDMETHODIMP OnTestKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten);
    STDMETHODIMP OnKeyDown(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten);
    STDMETHODIMP OnKeyUp(ITfContext *pic, WPARAM wParam, LPARAM lParam, BOOL *pfEaten);
    STDMETHODIMP OnPreservedKey(ITfContext *pic, REFGUID rguid, BOOL *pfEaten);

    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition *pComposition);
    STDMETHODIMP DoEditSession(TfEditCookie ec);
    STDMETHODIMP OnChange(REFGUID rguid);

    void SelectCandidate(int index);
    void PageCandidates(int delta);
    void MoveCandidates(int delta);
    void CommitText(const std::wstring &text);
    void ToggleEnglish();
    void ToggleScript();
    void SetLanguage(int which);
    void CycleMode();
    void ExitVMode();
    void OpenSettings();
    void ShowSettingsMenu();
    void ToggleGrammarGroup(const std::string &id);
    void InjectKey(const std::string &key);
    bool EnglishMode() const { return _english; }
    bool TraditionalMode() const { return _traditional; }
    const wchar_t *ModeLabel() const;

private:
    bool WantKey(WPARAM wParam) const;
    bool WillEat(WPARAM wParam) const;
    bool DirectField(ITfContext *pic, bool allowUia = true);
    void ClearForDirect(ITfContext *pic);
    bool CommitDirectChar(ITfContext *pic, WPARAM wParam, LPARAM lParam);
    bool CtrlTap() const;
    void NoteModifiers(WPARAM wParam, LPARAM lParam);
    bool HandleShortcut(ITfContext *pic, WPARAM wParam);
    void OpenVChoice(int index);
    bool KeyName(WPARAM wParam, std::string &name) const;
    void ApplyResult(const EngineResult &result);
    void RequestEdit(ITfContext *pic);
    void FlushGameSend();
    HRESULT StartComposition(TfEditCookie ec, ITfContext *pic, const std::wstring &text);
    HRESULT SetCompositionText(TfEditCookie ec, const std::wstring &text);
    HRESULT ClearComposition(TfEditCookie ec);
    HRESULT InsertText(TfEditCookie ec, ITfContext *pic, const std::wstring &text);
    HRESULT ReplaceBeforeCaret(TfEditCookie ec, ITfContext *pic, int count, const std::wstring &text);
    void MoveCandidateWindow(TfEditCookie ec);
    bool EnsureBroker();
    void RememberDocument(ITfDocumentMgr *document);
    bool AcquireContext(ITfContext **context);
    bool CommitFallback(const std::wstring &text);
    void ReadCompositionRect(TfEditCookie ec);
    void ReadCaretRect(TfEditCookie ec);
    bool StoreTextRect(RECT rc);
    RECT CompositionArea() const;

    LONG _ref = 1;
    ITfThreadMgr *_thread = nullptr;
    TfClientId _clientId = 0;
    DWORD _threadCookie = 0;
    bool _keySink = false;
    bool _composing = false;
    bool _picking = false;
    bool _shiftOnly = false;
    bool _ownEnd = false;
    bool _ctrlOnly = false;
    bool _ctrlRight = false;
    bool _vmode = false;
    bool _grid = false;
    bool CharRows() const;
    void ShowBrokerKey(const std::string &key);
    DWORD _shiftTick = 0;
    DWORD _ctrlTick = 0;
    bool _english = false;
    bool _traditional = false;
    bool _publishing = false;
    bool _lastWasDigit = false;
    DWORD _modeCookie = 0;
    void PublishInputMode();
    void WatchInputMode();
    void UnwatchInputMode();
    ITfComposition *_composition = nullptr;
    ITfContext *_compContext = nullptr;
    ITfContext *_context = nullptr;
    ITfContext *_pwPic = nullptr;
    HWND _pwHwnd = nullptr;
    DWORD _pwTick = 0;
    int _pwTries = 0;
    bool _pwValue = false;
    ITfDocumentMgr *_anchorDoc = nullptr;
    HWND _lastHwnd = nullptr;
    RECT _textArea{};
    bool _textAreaOk = false;
    EngineResult _pending;
    std::wstring _lastPreedit;
    std::wstring _gameSend;
};

void UiShow(const std::vector<std::wstring> &candidates, const std::vector<std::wstring> &categories, const RECT &textArea, int cursor = 0, const std::string &spans = {});
void UiShowBar();
void UiApplyGrammar(const std::wstring &flags);
void UiSetScheme(bool wubi);
void UiToggleSettings();
void UiShowSettingsAtCursor();
void UiShowNotice(const std::wstring &text, const RECT &anchor);
void UiShowClipboard();
void UiShowSymbols();
void UiHideSymbols();
void UiSymbolClose();
void UiSymbolShift(int delta);
void UiSymbolMove(int dx, int dy);
bool UiSymbolPick(int index);
bool UiSymbolCommitActive();
void UiShowEmoji();
bool Hotkey(const char *name);
bool UiCnPunct();
void UiHide();
void UiFollowFocus(bool documentFocused);
int UiCandidateChoice();
void UiClose();
void UiSetHandler(CTextService *service);
std::string UiSettingsState();
void UiToggleNamedHotkey(const char *name);
void UiToggleNamedBar(const char *name);
void UiCommitSpoken(int index);
bool RenderCandidates(const std::vector<std::wstring> &words, const RECT &area, int fontSize, int cursor = 0, const std::string &spans = {});
void RenderHide();
bool RenderSettings(int fontSize);
void StartRendererHost();
void DllAddRef();
void DllRelease();
void DllPinModule();
