#include "service.h"
#include "text.h"
#include <initguid.h>
#include <inputscope.h>
#include <algorithm>
#include <cstdio>
#include <utility>

using namespace miaomi;

namespace {

enum : UINT { kReply = WM_APP + 1, kPasteTimer = 1 };
constexpr wchar_t kMessageClass[] = L"MiaoMiMessages";

/// 在編輯時段裡執行一段程式
class Edit : public Object<ITfEditSession> {
public:
    explicit Edit(std::function<void(TfEditCookie)> f) : f_(std::move(f)) {}
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_ITfEditSession) { *out = nullptr; return E_NOINTERFACE; }
        *out = static_cast<ITfEditSession*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP DoEditSession(TfEditCookie ec) override { f_(ec); return S_OK; }
private:
    std::function<void(TfEditCookie)> f_;
};

/// 先要求立即執行，程式不允許時改成稍後執行
bool edit(ITfContext* c, TfClientId id, DWORD access, std::function<void(TfEditCookie)> f, bool later = true) {
    if (!c) return false;
    Com<Edit> e;
    e.Attach(new Edit(std::move(f)));
    HRESULT hr = E_FAIL;
    if (SUCCEEDED(c->RequestEditSession(id, e.Get(), access | TF_ES_SYNC, &hr)) && SUCCEEDED(hr)) return true;
    return later && SUCCEEDED(c->RequestEditSession(id, e.Get(), access | TF_ES_ASYNCDONTCARE, &hr)) && SUCCEEDED(hr);
}

bool compartment(IUnknown* owner, REFGUID id, LONG& value) {
    Com<ITfCompartmentMgr> m; Com<ITfCompartment> c;
    VARIANT v; VariantInit(&v);
    if (!owner || FAILED(owner->QueryInterface(IID_PPV_ARGS(&m))) || FAILED(m->GetCompartment(id, &c)) || c->GetValue(&v) != S_OK || v.vt != VT_I4) return false;
    value = v.lVal;
    return true;
}

bool selection(TfEditCookie ec, ITfContext* c, Com<ITfRange>& range) {
    TF_SELECTION s{};
    ULONG n = 0;
    if (FAILED(c->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &s, &n)) || !n) return false;
    range.Attach(s.range);
    return true;
}

/// 有沒有選取文字
bool hasSelection(TfEditCookie ec, ITfContext* c) {
    Com<ITfRange> range, copy;
    BOOL empty = TRUE;
    bool got = selection(ec, c, range);
    HRESULT hr = got ? range->IsEmpty(ec, &empty) : E_FAIL;
    wchar_t t[2]; ULONG n = 0;
    if (got && SUCCEEDED(range->Clone(&copy))) copy->GetText(ec, 0, t, 1, &n);
    printf("    TRACE got=%d hr=%lx empty=%d text=%lu\n", got, hr, empty, n); fflush(stdout);
    return (SUCCEEDED(hr) && !empty) || n > 0;
}

void caretAfter(TfEditCookie ec, ITfContext* c, ITfRange* range) {
    Com<ITfRange> end;
    if (FAILED(range->Clone(&end))) return;
    end->Collapse(ec, TF_ANCHOR_END);
    TF_SELECTION s{end.Get(), {TF_AE_NONE, FALSE}};
    c->SetSelection(ec, 1, &s);
}

Key keyOf(WPARAM w) {
    auto down = [](int v) { return (GetKeyState(v) & 0x8000) != 0; };
    return {(int)(w & 0xFF), down(VK_SHIFT), down(VK_CONTROL), down(VK_MENU), down(VK_LWIN) || down(VK_RWIN), (GetKeyState(VK_CAPITAL) & 1) != 0};
}

/// 組字的底線
class Underline : public Object<ITfDisplayAttributeInfo> {
public:
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_ITfDisplayAttributeInfo) { *out = nullptr; return E_NOINTERFACE; }
        *out = static_cast<ITfDisplayAttributeInfo*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP GetGUID(GUID* g) override { *g = kAttribute; return S_OK; }
    STDMETHODIMP GetDescription(BSTR* s) override { *s = SysAllocString(L"喵米組字"); return S_OK; }
    STDMETHODIMP GetAttributeInfo(TF_DISPLAYATTRIBUTE* a) override {
        *a = {};
        a->crText.type = a->crBk.type = a->crLine.type = TF_CT_NONE;
        a->lsStyle = TF_LS_SOLID;
        a->bAttr = TF_ATTR_INPUT;
        return S_OK;
    }
    STDMETHODIMP SetAttributeInfo(const TF_DISPLAYATTRIBUTE*) override { return E_NOTIMPL; }
    STDMETHODIMP Reset() override { return S_OK; }
};

class UnderlineEnum : public Object<IEnumTfDisplayAttributeInfo> {
public:
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_IEnumTfDisplayAttributeInfo) { *out = nullptr; return E_NOINTERFACE; }
        *out = static_cast<IEnumTfDisplayAttributeInfo*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP Clone(IEnumTfDisplayAttributeInfo** out) override { auto e = new UnderlineEnum; e->done_ = done_; *out = e; return S_OK; }
    STDMETHODIMP Next(ULONG n, ITfDisplayAttributeInfo** out, ULONG* got) override {
        ULONG count = n && !done_ ? 1 : 0;
        if (count) { out[0] = new Underline; done_ = true; }
        if (got) *got = count;
        return count == n ? S_OK : S_FALSE;
    }
    STDMETHODIMP Reset() override { done_ = false; return S_OK; }
    STDMETHODIMP Skip(ULONG n) override { if (n) done_ = true; return S_OK; }
private:
    bool done_ = false;
};

} // namespace

// MARK: - 啟用與停用

TextService::TextService() : engine_({std::make_shared<Table>(), [] () -> const Zhuyin& { return shared::zhuyin(); },
                                      [] () -> const Converter& { return shared::converter(); }}, coach_) {
    engine_.now = seconds;
    window_.onSelect = [this](size_t i) { keys_.select(keys_.pager.start() + i); apply(context_.Get()); };
    window_.onMoved = [this] { mascot_.reposition(window_, true); };
}

TextService::~TextService() = default;

STDMETHODIMP TextService::QueryInterface(REFIID iid, void** out) {
    if (iid == IID_IUnknown || iid == IID_ITfTextInputProcessor || iid == IID_ITfTextInputProcessorEx) *out = static_cast<ITfTextInputProcessorEx*>(this);
    else if (iid == IID_ITfThreadMgrEventSink) *out = static_cast<ITfThreadMgrEventSink*>(this);
    else if (iid == IID_ITfThreadFocusSink) *out = static_cast<ITfThreadFocusSink*>(this);
    else if (iid == IID_ITfKeyEventSink) *out = static_cast<ITfKeyEventSink*>(this);
    else if (iid == IID_ITfCompositionSink) *out = static_cast<ITfCompositionSink*>(this);
    else if (iid == IID_ITfCompartmentEventSink) *out = static_cast<ITfCompartmentEventSink*>(this);
    else if (iid == IID_ITfTextLayoutSink) *out = static_cast<ITfTextLayoutSink*>(this);
    else if (iid == IID_ITfDisplayAttributeProvider) *out = static_cast<ITfDisplayAttributeProvider*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}

STDMETHODIMP TextService::ActivateEx(ITfThreadMgr* mgr, TfClientId id, DWORD) {
    mgr_ = mgr;
    id_ = id;
    Com<ITfSource> source;
    Com<ITfKeystrokeMgr> strokes;
    if (FAILED(mgr_.As(&source)) || FAILED(source->AdviseSink(IID_ITfThreadMgrEventSink, static_cast<ITfThreadMgrEventSink*>(this), &mgrCookie_)) ||
        FAILED(mgr_.As(&strokes)) || FAILED(strokes->AdviseKeyEventSink(id_, this, TRUE))) { Deactivate(); return E_FAIL; }
    source->AdviseSink(IID_ITfThreadFocusSink, static_cast<ITfThreadFocusSink*>(this), &focusCookie_);

    Com<ITfCategoryMgr> categories;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&categories)))) categories->RegisterGUID(kAttribute, &attribute_);

    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = messageProc; c.hInstance = g_module; c.lpszClassName = kMessageClass;
    RegisterClassExW(&c);
    messages_ = CreateWindowExW(0, kMessageClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, g_module, this);

    // 從別的輸入法切過來一律回到中文
    engine_.setEnglish(false);
    setOpen(true);
    Com<ITfCompartmentMgr> compartments; Com<ITfCompartment> open; Com<ITfSource> openSource;
    if (SUCCEEDED(mgr_.As(&compartments)) && SUCCEEDED(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &open)) && SUCCEEDED(open.As(&openSource)))
        openSource->AdviseSink(IID_ITfCompartmentEventSink, static_cast<ITfCompartmentEventSink*>(this), &openCookie_);

    button_ = new ModeButton(this);
    Com<ITfLangBarItemMgr> bar;
    if (SUCCEEDED(mgr_.As(&bar))) bar->AddItem(button_);

    refreshSettings();
    Com<ITfDocumentMgr> doc;
    if (SUCCEEDED(mgr_->GetFocus(&doc))) checkPassword(doc.Get());

    // 剛打開的程式也會走到這裡，只有使用者切換輸入法時才提示
    FILETIME born{}, other, now;
    GetThreadTimes(GetCurrentThread(), &born, &other, &other, &other);
    GetSystemTimeAsFileTime(&now);
    auto ticks = [](FILETIME f) { return (uint64_t)f.dwHighDateTime << 32 | f.dwLowDateTime; };
    bool switched = ticks(now) - ticks(born) > 30'000'000 && GetWindowThreadProcessId(GetForegroundWindow(), nullptr) == GetCurrentThreadId();
    if (snap_->table->empty()) {
        static std::atomic<bool> asked = false;
        if (!asked.exchange(true)) shared::send("setup");
        if (switched) hint_.show("還沒有字表：從開始功能表打開「喵米」匯入 liu.cin", 4);
    } else if (switched && snap_->settings.activateToast) {
        toast_.show(engine_.modeLabel(), 0.8);
    }
    return S_OK;
}

STDMETHODIMP TextService::Deactivate() {
    AddRef();
    finish();
    hideCandidates();
    mascot_.dismiss();
    watchLayout(nullptr);
    if (button_) {
        Com<ITfLangBarItemMgr> bar;
        if (SUCCEEDED(mgr_.As(&bar))) bar->RemoveItem(button_);
        button_->detach();
        button_->Release();
        button_ = nullptr;
    }
    Com<ITfCompartmentMgr> compartments; Com<ITfCompartment> open; Com<ITfSource> source;
    if (openCookie_ != TF_INVALID_COOKIE && SUCCEEDED(mgr_.As(&compartments)) && SUCCEEDED(compartments->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &open)) &&
        SUCCEEDED(open.As(&source))) source->UnadviseSink(openCookie_);
    Com<ITfKeystrokeMgr> strokes;
    if (mgr_ && SUCCEEDED(mgr_.As(&strokes))) strokes->UnadviseKeyEventSink(id_);
    if (mgr_ && SUCCEEDED(mgr_.As(&source))) for (DWORD* k : {&mgrCookie_, &focusCookie_}) if (*k != TF_INVALID_COOKIE) source->UnadviseSink(*k);
    mgrCookie_ = focusCookie_ = openCookie_ = TF_INVALID_COOKIE;
    window_.destroy(); mascot_.destroy(); toast_.destroy(); hint_.destroy();
    if (messages_) DestroyWindow(messages_);
    messages_ = nullptr;
    composition_.Reset(); context_.Reset(); mgr_.Reset();
    id_ = TF_CLIENTID_NULL;
    Release();
    return S_OK;
}

void TextService::refreshSettings(bool force) {
    auto next = shared::current(true, force);
    if (next == snap_) return;
    snap_ = next;
    auto& s = snap_->settings;
    engine_.setTable(snap_->table);
    engine_.coachEnabled = s.coach;
    coach_->adopted = s.adopted;
    keys_.horizontal = s.horizontal || s.fixed;
    keys_.toggleKey = s.toggleKey;
    if (!s.mascot) mascot_.dismiss();
}

// MARK: - 按鍵

bool TextService::usable(ITfContext* c) {
    if (!c || password_) return false;
    LONG v = 0;
    if (compartment(c, GUID_COMPARTMENT_KEYBOARD_DISABLED, v) && v) return false;
    if (compartment(c, GUID_COMPARTMENT_EMPTYCONTEXT, v) && v) return false;
    if (compartment(mgr_.Get(), GUID_COMPARTMENT_KEYBOARD_DISABLED, v) && v) return false;
    TF_STATUS s{};
    return FAILED(c->GetStatus(&s)) || !(s.dwDynamicFlags & TF_SD_READONLY);
}

STDMETHODIMP TextService::OnTestKeyDown(ITfContext* c, WPARAM w, LPARAM, BOOL* eaten) {
    auto k = keyOf(w);
    tap_.down(k, seconds());
    *eaten = usable(c) && keys_.wants(k);
    return S_OK;
}

STDMETHODIMP TextService::OnKeyDown(ITfContext* c, WPARAM w, LPARAM, BOOL* eaten) {
    auto k = keyOf(w);
    tap_.down(k, seconds());
    *eaten = usable(c) && keys_.handle(k);
    if (*eaten) { apply(c); setOpen(!engine_.english()); }
    return S_OK;
}

STDMETHODIMP TextService::OnTestKeyUp(ITfContext* c, WPARAM w, LPARAM, BOOL* eaten) {
    *eaten = FALSE;   // Shift 放開也要讓程式收到
    if ((w & 0xFF) == VK_SHIFT && tap_.up(seconds()) && snap_->settings.shiftToggle && usable(c)) {
        engine_.toggleEnglish();
        keys_.sync();
        apply(c);
        setOpen(!engine_.english());
    }
    return S_OK;
}

void TextService::toggleEnglish() {
    engine_.toggleEnglish();
    keys_.sync();
    Com<ITfDocumentMgr> doc; Com<ITfContext> c;
    if (mgr_ && SUCCEEDED(mgr_->GetFocus(&doc)) && doc) doc->GetTop(&c);
    apply(c.Get());
    setOpen(!engine_.english());
}

/// 中文＝輸入法開啟，英文＝關閉。系統的 Ctrl+空白鍵與程式本身也會改這個狀態
void TextService::setOpen(bool open) {
    Com<ITfCompartmentMgr> m; Com<ITfCompartment> c;
    LONG now = -1;
    if (mgr_ && !(compartment(mgr_.Get(), GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, now) && (now != 0) == open) &&
        SUCCEEDED(mgr_.As(&m)) && SUCCEEDED(m->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &c))) {
        VARIANT v; VariantInit(&v);
        v.vt = VT_I4; v.lVal = open;
        settingOpen_ = true;
        c->SetValue(id_, &v);
        settingOpen_ = false;
    }
    if (button_) button_->update();
}

STDMETHODIMP TextService::OnChange(REFGUID id) {
    LONG open = 1;
    if (id == GUID_COMPARTMENT_KEYBOARD_OPENCLOSE && !settingOpen_ && compartment(mgr_.Get(), id, open) && (open == 0) != engine_.english()) toggleEnglish();
    return S_OK;
}

// MARK: - 焦點

STDMETHODIMP TextService::OnSetFocus(ITfDocumentMgr* now, ITfDocumentMgr*) {
    finish();
    tap_.cancel();
    refreshSettings();
    checkPassword(now);
    return S_OK;
}

STDMETHODIMP TextService::OnKillThreadFocus() {
    finish();
    mascot_.dismiss();
    toast_.hide(); hint_.hide();
    tap_.cancel();
    return S_OK;
}

void TextService::finish() {
    auto text = engine_.finish();
    keys_.sync();
    if (composition_ && context_) {
        AddRef();
        edit(context_.Get(), id_, TF_ES_READWRITE, [this, text](TfEditCookie ec) { endComposition(ec, text); Release(); });
    }
    selectionKept_ = false;
    hideCandidates();
    if (coach_->newHints || coach_->newAdopted) {   // 只回報次數，不含是哪些字
        shared::send("coach " + std::to_string(coach_->newHints) + " " + std::to_string(coach_->newAdopted));
        coach_->newHints = coach_->newAdopted = 0;
    }
}

/// 密碼欄停用輸入法與所有附加功能
void TextService::checkPassword(ITfDocumentMgr* doc) {
    password_ = false;
    Com<ITfContext> c;
    if (!doc || FAILED(doc->GetTop(&c)) || !c) return;
    AddRef();
    bool queued = edit(c.Get(), id_, TF_ES_READ, [this, c](TfEditCookie ec) {
        Com<ITfReadOnlyProperty> prop; Com<ITfRange> range; Com<ITfInputScope> scope;
        VARIANT v; VariantInit(&v);
        if (SUCCEEDED(c->GetAppProperty(GUID_PROP_INPUTSCOPE, &prop)) && prop && selection(ec, c.Get(), range) &&
            SUCCEEDED(prop->GetValue(ec, range.Get(), &v)) && v.vt == VT_UNKNOWN && v.punkVal && SUCCEEDED(v.punkVal->QueryInterface(IID_PPV_ARGS(&scope)))) {
            InputScope* list = nullptr;
            UINT n = 0;
            if (SUCCEEDED(scope->GetInputScopes(&list, &n))) {
                for (UINT i = 0; i < n; i++) if (list[i] == IS_PASSWORD || list[i] == IS_NUMERIC_PASSWORD) password_ = true;
                CoTaskMemFree(list);
            }
        }
        VariantClear(&v);
        Release();
    });
    if (!queued) Release();
}

// MARK: - 寫入文件

void TextService::apply(ITfContext* c) {
    auto actions = engine_.take();
    if (!c) {   // 沒有輸入框，只顯示提示
        for (auto& a : actions) if (a.kind != Action::Compose && a.kind != Action::Commit && a.kind != Action::Clear) act(a);
        updateCandidates();
        return;
    }
    context_ = c;
    AddRef();
    Com<ITfContext> keep = c;
    if (!edit(c, id_, TF_ES_READWRITE, [this, keep, actions](TfEditCookie ec) { perform(ec, keep.Get(), actions); Release(); })) Release();
    // 編輯時段結束後才顯示視窗與連線
    for (auto& a : actions) act(a);
    updateCandidates();
}

void TextService::perform(TfEditCookie ec, ITfContext* c, const Actions& actions) {
    for (auto& a : actions) switch (a.kind) {
        case Action::Compose: compose(ec, c, a.text); break;
        case Action::Clear: clear(ec, c); break;
        case Action::Commit: commit(ec, c, a.text); break;
        default: break;
    }
    if (!engine_.candidates().empty()) locate(ec, c);
}

void TextService::compose(TfEditCookie ec, ITfContext* c, const std::string& text) {
    Com<ITfRange> range;
    if (!selectionKept_ && !composition_ && text == ",") {
        if (hasSelection(ec, c)) selectionKept_ = true;
    }
    if (selectionKept_) {
        selectionKept_ = Engine::keepsSelection(text);
        if (selectionKept_) return;   // 由 act() 以小提示顯示目前打的指令
    }
    if (!composition_) {
        Com<ITfInsertAtSelection> insert; Com<ITfContextComposition> owner;
        if (FAILED(c->QueryInterface(IID_PPV_ARGS(&insert))) || FAILED(insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range)) || !range) return;
        if (FAILED(c->QueryInterface(IID_PPV_ARGS(&owner))) || FAILED(owner->StartComposition(ec, range.Get(), this, &composition_)) || !composition_) return;
        watchLayout(c);
    }
    range.Reset();
    if (FAILED(composition_->GetRange(&range))) return;
    auto w = wide(text);
    range->SetText(ec, 0, w.data(), (LONG)w.size());
    Com<ITfProperty> prop;
    if (attribute_ != TF_INVALID_GUIDATOM && SUCCEEDED(c->GetProperty(GUID_PROP_ATTRIBUTE, &prop))) {
        VARIANT v; VariantInit(&v);
        v.vt = VT_I4; v.lVal = (LONG)attribute_;
        prop->SetValue(ec, range.Get(), &v);
    }
    caretAfter(ec, c, range.Get());
}

/// 把組字範圍換成 text 並結束組字
void TextService::endComposition(TfEditCookie ec, const std::string& text) {
    if (!composition_) return;
    auto comp = composition_;
    composition_.Reset();
    Com<ITfRange> range; Com<ITfContext> c; Com<ITfProperty> prop;
    if (SUCCEEDED(comp->GetRange(&range))) {
        auto w = wide(text);
        range->SetText(ec, 0, w.data(), (LONG)w.size());
        if (SUCCEEDED(range->GetContext(&c))) {
            if (SUCCEEDED(c->GetProperty(GUID_PROP_ATTRIBUTE, &prop))) prop->Clear(ec, range.Get());
            caretAfter(ec, c.Get(), range.Get());
        }
    }
    comp->EndComposition(ec);
    watchLayout(nullptr);
}

void TextService::clear(TfEditCookie ec, ITfContext*) {
    // 沒有組字內容可清；此時寫入空字串會刪掉選取的文字
    if (selectionKept_) { selectionKept_ = false; return; }
    endComposition(ec, "");
}

void TextService::commit(TfEditCookie ec, ITfContext* c, const std::string& text) {
    selectionKept_ = false;
    if (composition_) { endComposition(ec, text); return; }
    Com<ITfInsertAtSelection> insert; Com<ITfRange> range;
    auto w = wide(text);
    if (SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&insert))) && SUCCEEDED(insert->InsertTextAtSelection(ec, 0, w.data(), (LONG)w.size(), &range)) && range) caretAfter(ec, c, range.Get());
}

/// 程式自己結束了組字（例如用滑鼠點別的地方）
STDMETHODIMP TextService::OnCompositionTerminated(TfEditCookie ec, ITfComposition* comp) {
    if (!composition_ || comp != composition_.Get()) return S_OK;
    auto text = engine_.finish();
    keys_.sync();
    composition_.Reset();
    Com<ITfRange> range;
    if (SUCCEEDED(comp->GetRange(&range))) {
        auto w = wide(text);
        range->SetText(ec, 0, w.data(), (LONG)w.size());
    }
    watchLayout(nullptr);
    hideCandidates();
    return S_OK;
}

// MARK: - 提示與其他動作

void TextService::act(const Action& a) {
    switch (a.kind) {
    case Action::Compose:
        if (selectionKept_ && a.text.starts_with(",,")) hint_.show(upper(a.text), 1.5);
        break;
    case Action::Commit: mascot_.committed(); break;
    case Action::Toast: toast_.show(a.text, 0.8); break;
    case Action::Hint: hint_.show(a.text, a.seconds); break;
    case Action::Coach:   // 由貓娘說；她不在場時，提示改用小框，誇獎就省略
        if (!mascot_.say(a.lesson) && !a.lesson.learned()) hint_.show(a.lesson.text + " → " + a.lesson.code, 1.5);
        break;
    case Action::Reload:
        refreshSettings(true);
        toast_.show("字表已重載", 0.8);
        break;
    case Action::Paste: paste(a.text); break;
    case Action::Signal:
    case Action::Command:
        AllowSetForegroundWindow(ASFW_ANY);   // 喵米的視窗才能跳到最前面
        command_ = a.kind == Action::Command ? a.text : "";
        shared::send((command_.empty() ? "" : "run ") + a.text, messages_, kReply);
        break;
    default: break;
    }
}

/// 剪貼簿只留純文字，需要時轉換繁簡，再送出 Ctrl+V
void TextService::paste(const std::string& how) {
    std::wstring text;
    if (OpenClipboard(messages_)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (auto p = (const wchar_t*)GlobalLock(h)) { text = p; GlobalUnlock(h); }
        CloseClipboard();
    }
    if (text.empty()) { toast_.show("剪貼簿為空", 0.8); return; }
    if (how != "v") {
        DWORD flag = how == "vt" ? LCMAP_TRADITIONAL_CHINESE : LCMAP_SIMPLIFIED_CHINESE;
        std::wstring out(LCMapStringEx(L"zh-TW", flag, text.data(), (int)text.size(), nullptr, 0, nullptr, nullptr, 0), 0);
        if (LCMapStringEx(L"zh-TW", flag, text.data(), (int)text.size(), out.data(), (int)out.size(), nullptr, nullptr, 0)) text = out;
    }
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (text.size() + 1) * sizeof(wchar_t));
    if (!h) return;
    memcpy(GlobalLock(h), text.c_str(), (text.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(h);
    bool ok = false;
    if (OpenClipboard(messages_)) { EmptyClipboard(); ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr; CloseClipboard(); }
    if (!ok) { GlobalFree(h); toast_.show("無法使用剪貼簿", 0.8); return; }
    SetTimer(messages_, kPasteTimer, 50, nullptr);   // 等這次按鍵處理完
}

LRESULT CALLBACK TextService::messageProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)l)->lpCreateParams);
    auto self = (TextService*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (self && m == WM_TIMER && w == kPasteTimer) {
        KillTimer(h, kPasteTimer);
        INPUT in[4]{};
        for (auto& i : in) i.type = INPUT_KEYBOARD;
        in[0].ki.wVk = in[3].ki.wVk = VK_CONTROL;
        in[1].ki.wVk = in[2].ki.wVk = 'V';
        in[2].ki.dwFlags = in[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(4, in, sizeof(INPUT));
        return 0;
    }
    if (self && m == kReply) {
        auto r = (shared::Reply)w;
        if (r == shared::Reply::offline) self->hint_.show("喵米沒有在執行，請從開始功能表打開「喵米」", 2.5);
        else if (r == shared::Reply::unknown && !self->command_.empty()) self->hint_.show("沒有 ,," + upper(self->command_) + " 這個指令，打 ,,H 看說明", 2);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void TextService::showMenu(POINT pt) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, engine_.english() ? L"切換到中文" : L"切換到英文");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 2, L"喵米設定⋯");
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP, pt.x, pt.y, 0, 0, nullptr, nullptr, g_module, nullptr);
    SetForegroundWindow(h);   // 點別的地方時選單才會關
    int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_BOTTOMALIGN, pt.x, pt.y, 0, h, nullptr);
    DestroyWindow(h);
    DestroyMenu(menu);
    if (pick == 1) toggleEnglish();
    if (pick == 2) { AllowSetForegroundWindow(ASFW_ANY); command_.clear(); shared::send("settings", messages_, kReply); }
}

// MARK: - 選字窗

/// 找出游標位置
void TextService::locate(TfEditCookie ec, ITfContext* c) {
    Com<ITfContextView> view; Com<ITfRange> range;
    RECT r{};
    BOOL clipped = FALSE;
    bool had = std::exchange(hasCaret_, false);
    view_ = nullptr;
    if (SUCCEEDED(c->GetActiveView(&view)) && view) {
        view->GetWnd(&view_);
        if (composition_) composition_->GetRange(&range); else selection(ec, c, range);
        HRESULT hr = range ? view->GetTextExt(ec, range.Get(), &r, &clipped) : E_FAIL;
        if (SUCCEEDED(hr) && r.bottom > r.top) hasCaret_ = true;
        else if (hr == TF_E_NOLAYOUT && had) { hasCaret_ = true; return; }   // 程式還沒排好版，先留在原位，等 OnLayoutChange
    }
    if (!view_) view_ = GetFocus();
    if (!hasCaret_) {
        GUITHREADINFO g{sizeof g};
        if (GetGUIThreadInfo(GetCurrentThreadId(), &g) && g.hwndCaret && g.rcCaret.bottom > g.rcCaret.top) {
            r = g.rcCaret;
            MapWindowPoints(g.hwndCaret, nullptr, (POINT*)&r, 2);
            hasCaret_ = true;
        }
    }
    if (hasCaret_ && !MonitorFromRect(&r, MONITOR_DEFAULTTONULL)) hasCaret_ = false;
    caret_ = {r.left, r.top, std::max(1L, r.right - r.left), r.bottom - r.top};
}

STDMETHODIMP TextService::OnLayoutChange(ITfContext* c, TfLayoutCode code, ITfContextView*) {
    if (code != TF_LC_CHANGE || engine_.candidates().empty()) return S_OK;
    AddRef();
    Com<ITfContext> keep = c;
    // 這裡不能要求立即執行
    Com<Edit> e;
    e.Attach(new Edit([this, keep](TfEditCookie ec) {
        auto before = caret_;
        bool had = hasCaret_;
        if (!engine_.candidates().empty()) {
            locate(ec, keep.Get());
            if (!(before == caret_) || had != hasCaret_) updateCandidates();
        }
        Release();
    }));
    HRESULT hr = E_FAIL;
    if (FAILED(c->RequestEditSession(id_, e.Get(), TF_ES_READ | TF_ES_ASYNCDONTCARE, &hr)) || FAILED(hr)) Release();
    return S_OK;
}

void TextService::watchLayout(ITfContext* c) {
    Com<ITfSource> s;
    if (layoutContext_ && layoutCookie_ != TF_INVALID_COOKIE && SUCCEEDED(layoutContext_.As(&s))) s->UnadviseSink(layoutCookie_);
    layoutCookie_ = TF_INVALID_COOKIE;
    layoutContext_ = c;
    if (c && SUCCEEDED(layoutContext_.As(&s))) s->AdviseSink(IID_ITfTextLayoutSink, static_cast<ITfTextLayoutSink*>(this), &layoutCookie_);
}

CandidateWindow::State TextService::pageState() {
    auto& p = keys_.pager;
    CandidateWindow::State s;
    s.items.assign(p.items.begin() + p.start(), p.items.begin() + p.end());
    s.keys = engine_.table().selKeys();
    s.composing = engine_.composing();
    if (auto m = engine_.modeLabel(); m != "繁中") s.mode = m;
    s.highlight = p.highlights() ? int(p.index - p.start()) : -1;
    s.page = p.start() / Pager::kPage;
    s.pages = p.pages();
    s.numbered = !p.compact();
    return s;
}

void TextService::updateCandidates() {
    if (keys_.pager.items.empty()) { hideCandidates(); return; }
    Com<ITfUIElementMgr> ui;
    if (mgr_) mgr_.As(&ui);
    if (!element_) {
        element_ = new CandidateElement(this);
        BOOL show = TRUE;
        if (!ui || FAILED(ui->BeginUIElement(element_, &show, &elementId_))) { show = TRUE; elementId_ = TF_INVALID_UIELEMENTID; }
        drawSelf_ = show;
    } else if (ui && elementId_ != TF_INVALID_UIELEMENTID) ui->UpdateUIElement(elementId_);
    if (!drawSelf_) return;
    window_.show(view_, pageState(), snap_->settings, hasCaret_ ? &caret_ : nullptr);
    if (snap_->settings.mascot) mascot_.follow(view_, window_, snap_->settings.fixed || !hasCaret_);
}

void TextService::hideCandidates() {
    if (element_) {
        Com<ITfUIElementMgr> ui;
        if (elementId_ != TF_INVALID_UIELEMENTID && mgr_ && SUCCEEDED(mgr_.As(&ui))) ui->EndUIElement(elementId_);
        element_->detach();
        element_->Release();
        element_ = nullptr;
        elementId_ = TF_INVALID_UIELEMENTID;
    }
    window_.hide();
    mascot_.panelClosed(snap_ && (snap_->settings.fixed || !hasCaret_));
}

STDMETHODIMP TextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** out) { *out = new UnderlineEnum; return S_OK; }
STDMETHODIMP TextService::GetDisplayAttributeInfo(REFGUID id, ITfDisplayAttributeInfo** out) {
    if (id != kAttribute) { *out = nullptr; return E_INVALIDARG; }
    *out = new Underline;
    return S_OK;
}

// MARK: - 候選字介面

STDMETHODIMP CandidateElement::QueryInterface(REFIID iid, void** out) {
    if (iid != IID_IUnknown && iid != IID_ITfUIElement && iid != IID_ITfCandidateListUIElement) { *out = nullptr; return E_NOINTERFACE; }
    *out = static_cast<ITfCandidateListUIElement*>(this); AddRef(); return S_OK;
}
STDMETHODIMP CandidateElement::GetDescription(BSTR* s) { *s = SysAllocString(L"喵米選字窗"); return S_OK; }
STDMETHODIMP CandidateElement::Show(BOOL show) {
    if (!service_) return E_FAIL;
    service_->drawSelf_ = show;
    if (!show) { service_->window_.hide(); service_->mascot_.dismiss(); } else service_->updateCandidates();
    return S_OK;
}
STDMETHODIMP CandidateElement::IsShown(BOOL* shown) { *shown = service_ && service_->window_.visible(); return S_OK; }
STDMETHODIMP CandidateElement::GetUpdatedFlags(DWORD* f) {
    *f = TF_CLUIE_DOCUMENTMGR | TF_CLUIE_COUNT | TF_CLUIE_SELECTION | TF_CLUIE_STRING | TF_CLUIE_PAGEINDEX | TF_CLUIE_CURRENTPAGE;
    return S_OK;
}
STDMETHODIMP CandidateElement::GetDocumentMgr(ITfDocumentMgr** doc) { *doc = nullptr; return service_ && service_->mgr_ ? service_->mgr_->GetFocus(doc) : E_FAIL; }
STDMETHODIMP CandidateElement::GetCount(UINT* n) { *n = service_ ? (UINT)service_->keys_.pager.items.size() : 0; return S_OK; }
STDMETHODIMP CandidateElement::GetSelection(UINT* i) { *i = service_ ? (UINT)service_->keys_.pager.index : 0; return S_OK; }
STDMETHODIMP CandidateElement::GetString(UINT i, BSTR* s) {
    if (!service_ || i >= service_->keys_.pager.items.size()) { *s = nullptr; return E_INVALIDARG; }
    *s = SysAllocString(wide(service_->keys_.pager.items[i]).c_str());
    return S_OK;
}
STDMETHODIMP CandidateElement::GetPageIndex(UINT* index, UINT size, UINT* count) {
    *count = service_ ? (UINT)service_->keys_.pager.pages() : 0;
    if (index) { if (size < *count) return E_INVALIDARG; for (UINT i = 0; i < *count; i++) index[i] = i * (UINT)Pager::kPage; }
    return S_OK;
}
STDMETHODIMP CandidateElement::GetCurrentPage(UINT* page) { *page = service_ ? UINT(service_->keys_.pager.start() / Pager::kPage) : 0; return S_OK; }

// MARK: - 工作列按鈕

STDMETHODIMP ModeButton::QueryInterface(REFIID iid, void** out) {
    if (iid == IID_IUnknown || iid == IID_ITfLangBarItem || iid == IID_ITfLangBarItemButton) *out = static_cast<ITfLangBarItemButton*>(this);
    else if (iid == IID_ITfSource) *out = static_cast<ITfSource*>(this);
    else { *out = nullptr; return E_NOINTERFACE; }
    AddRef();
    return S_OK;
}
void ModeButton::update() { if (sink_) sink_->OnUpdate(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP); }
STDMETHODIMP ModeButton::GetInfo(TF_LANGBARITEMINFO* info) {
    *info = {};
    info->clsidService = kClsid;
    info->guidItem = {0x2C77A81E, 0x41CC, 0x4178, {0xA3, 0xA7, 0x5F, 0x8A, 0x98, 0x75, 0x68, 0xE6}};   // GUID_LBI_INPUTMODE
    info->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY;
    wcscpy_s(info->szDescription, L"喵米");
    return S_OK;
}
STDMETHODIMP ModeButton::GetTooltipString(BSTR* s) { *s = SysAllocString(L"喵米：點一下切換中文／英文，按右鍵開啟設定"); return S_OK; }
STDMETHODIMP ModeButton::GetText(BSTR* s) { *s = SysAllocString(service_ && service_->english() ? L"英文" : L"中文"); return S_OK; }
STDMETHODIMP ModeButton::GetIcon(HICON* icon) { *icon = modeIcon(service_ && service_->english()); return *icon ? S_OK : E_FAIL; }
STDMETHODIMP ModeButton::OnClick(TfLBIClick click, POINT pt, const RECT*) {
    if (!service_) return S_OK;
    if (click == TF_LBI_CLK_LEFT) service_->toggleEnglish(); else service_->showMenu(pt);
    return S_OK;
}
STDMETHODIMP ModeButton::AdviseSink(REFIID iid, IUnknown* sink, DWORD* cookie) {
    if (iid != IID_ITfLangBarItemSink) return CONNECT_E_CANNOTCONNECT;
    if (sink_) return CONNECT_E_ADVISELIMIT;
    *cookie = 1;
    return sink->QueryInterface(IID_PPV_ARGS(&sink_));
}
STDMETHODIMP ModeButton::UnadviseSink(DWORD) { sink_.Reset(); return S_OK; }
