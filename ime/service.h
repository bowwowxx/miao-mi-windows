#pragma once
// 與 Windows 文字服務（TSF）的整合：收按鍵、寫入文件、管理組字範圍。規則都在 core/。
#include "common.h"
#include "ui.h"

class TextService;

/// 工作列的中／英按鈕
class ModeButton : public Object<ITfLangBarItemButton, ITfSource> {
public:
    explicit ModeButton(TextService* s) : service_(s) {}
    void detach() { service_ = nullptr; }
    void update();
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override;
    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* info) override;
    STDMETHODIMP GetStatus(DWORD* s) override { *s = 0; return S_OK; }
    STDMETHODIMP Show(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP GetTooltipString(BSTR* s) override;
    STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT* area) override;
    STDMETHODIMP InitMenu(ITfMenu*) override { return S_OK; }
    STDMETHODIMP OnMenuSelect(UINT) override { return S_OK; }
    STDMETHODIMP GetIcon(HICON* icon) override;
    STDMETHODIMP GetText(BSTR* s) override;
    STDMETHODIMP AdviseSink(REFIID iid, IUnknown* sink, DWORD* cookie) override;
    STDMETHODIMP UnadviseSink(DWORD cookie) override;
private:
    TextService* service_;
    Com<ITfLangBarItemSink> sink_;
};

/// 讓自己畫介面的程式（例如全螢幕遊戲）取得候選字
class CandidateElement : public Object<ITfCandidateListUIElement> {
public:
    explicit CandidateElement(TextService* s) : service_(s) {}
    void detach() { service_ = nullptr; }
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override;
    STDMETHODIMP GetDescription(BSTR* s) override;
    STDMETHODIMP GetGUID(GUID* g) override { *g = kCandidateUI; return S_OK; }
    STDMETHODIMP Show(BOOL show) override;
    STDMETHODIMP IsShown(BOOL* shown) override;
    STDMETHODIMP GetUpdatedFlags(DWORD* flags) override;
    STDMETHODIMP GetDocumentMgr(ITfDocumentMgr** doc) override;
    STDMETHODIMP GetCount(UINT* n) override;
    STDMETHODIMP GetSelection(UINT* i) override;
    STDMETHODIMP GetString(UINT i, BSTR* s) override;
    STDMETHODIMP GetPageIndex(UINT* index, UINT size, UINT* count) override;
    STDMETHODIMP SetPageIndex(UINT*, UINT) override { return E_NOTIMPL; }
    STDMETHODIMP GetCurrentPage(UINT* page) override;
private:
    TextService* service_;
};

class TextService : public Object<ITfTextInputProcessorEx, ITfThreadMgrEventSink, ITfThreadFocusSink, ITfKeyEventSink, ITfCompositionSink,
                                  ITfCompartmentEventSink, ITfTextLayoutSink, ITfDisplayAttributeProvider> {
public:
    TextService();
    ~TextService() override;
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override;

    // ITfTextInputProcessorEx
    STDMETHODIMP Activate(ITfThreadMgr* mgr, TfClientId id) override { return ActivateEx(mgr, id, 0); }
    STDMETHODIMP ActivateEx(ITfThreadMgr* mgr, TfClientId id, DWORD flags) override;
    STDMETHODIMP Deactivate() override;
    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr* before) override;
    STDMETHODIMP OnPushContext(ITfContext*) override { return S_OK; }
    STDMETHODIMP OnPopContext(ITfContext*) override { return S_OK; }
    // ITfThreadFocusSink
    STDMETHODIMP OnSetThreadFocus() override { return S_OK; }
    STDMETHODIMP OnKillThreadFocus() override;
    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL) override { return S_OK; }
    STDMETHODIMP OnTestKeyDown(ITfContext* c, WPARAM w, LPARAM l, BOOL* eaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* c, WPARAM w, LPARAM l, BOOL* eaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* c, WPARAM w, LPARAM l, BOOL* eaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* c, WPARAM w, LPARAM l, BOOL* eaten) override { return OnTestKeyUp(c, w, l, eaten); }
    STDMETHODIMP OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) override { *eaten = FALSE; return S_OK; }
    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ec, ITfComposition* comp) override;
    // ITfCompartmentEventSink
    STDMETHODIMP OnChange(REFGUID id) override;
    // ITfTextLayoutSink
    STDMETHODIMP OnLayoutChange(ITfContext* c, TfLayoutCode code, ITfContextView*) override;
    // ITfDisplayAttributeProvider
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** out) override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID id, ITfDisplayAttributeInfo** out) override;

    bool english() const { return engine_.english(); }
    void toggleEnglish();
    void showMenu(POINT pt);

private:
    friend class CandidateElement;
    using Actions = std::vector<miaomi::Action>;

    bool usable(ITfContext* c);
    void refreshSettings(bool force = false);
    /// 執行引擎排好的動作
    void apply(ITfContext* c);
    void perform(TfEditCookie ec, ITfContext* c, const Actions& actions);
    void compose(TfEditCookie ec, ITfContext* c, const std::string& text);
    void clear(TfEditCookie ec, ITfContext* c);
    void commit(TfEditCookie ec, ITfContext* c, const std::string& text);
    void endComposition(TfEditCookie ec, const std::string& text);
    /// 換輸入框、換程式時，把打到一半的字送出或清掉
    void finish();
    void act(const miaomi::Action& a);
    void paste(const std::string& how);
    void locate(TfEditCookie ec, ITfContext* c);
    void updateCandidates();
    void hideCandidates();
    void watchLayout(ITfContext* c);
    void checkPassword(ITfDocumentMgr* doc);
    void setOpen(bool open);
    CandidateWindow::State pageState();

    static LRESULT CALLBACK messageProc(HWND h, UINT m, WPARAM w, LPARAM l);

    TfClientId id_ = TF_CLIENTID_NULL;
    Com<ITfThreadMgr> mgr_;
    DWORD mgrCookie_ = TF_INVALID_COOKIE, focusCookie_ = TF_INVALID_COOKIE, openCookie_ = TF_INVALID_COOKIE, layoutCookie_ = TF_INVALID_COOKIE;
    Com<ITfContext> layoutContext_, context_;
    Com<ITfComposition> composition_;
    TfGuidAtom attribute_ = TF_INVALID_GUIDATOM;
    ModeButton* button_ = nullptr;
    HWND messages_ = nullptr;

    std::shared_ptr<const Snapshot> snap_;
    std::shared_ptr<miaomi::CodeCoach> coach_ = std::make_shared<miaomi::CodeCoach>();
    miaomi::Engine engine_;
    miaomi::KeyHandler keys_{engine_};
    miaomi::ShiftTap tap_;

    bool selectionKept_ = false;   // 有選取文字，而且 `,`／`,,` 指令還沒寫進文件
    bool password_ = false, settingOpen_ = false;
    bool hasCaret_ = false;
    miaomi::Rect caret_;
    HWND view_ = nullptr;
    std::string command_;          // 正在詢問喵米程式的自訂指令

    CandidateWindow window_;
    Mascot mascot_;
    Toast toast_{36, 0}, hint_{15, 60};
    CandidateElement* element_ = nullptr;
    DWORD elementId_ = TF_INVALID_UIELEMENTID;
    bool drawSelf_ = true;
};
