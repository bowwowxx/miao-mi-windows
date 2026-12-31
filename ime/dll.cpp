// DLL 進入點、註冊，以及給喵米程式呼叫的字表編譯函式。
#include "service.h"
#include "table.h"
#include <strsafe.h>

HINSTANCE g_module;
std::atomic<long> g_refs = 0;

namespace {

class Factory : public Object<IClassFactory> {
public:
    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (iid != IID_IUnknown && iid != IID_IClassFactory) { *out = nullptr; return E_NOINTERFACE; }
        *out = static_cast<IClassFactory*>(this); AddRef(); return S_OK;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID iid, void** out) override {
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        Com<TextService> s;
        s.Attach(new TextService);
        return s->QueryInterface(iid, out);
    }
    STDMETHODIMP LockServer(BOOL lock) override { g_refs += lock ? 1 : -1; return S_OK; }
};

std::wstring clsidKey() {
    wchar_t id[40];
    StringFromGUID2(kClsid, id, 40);
    return L"SOFTWARE\\Classes\\CLSID\\" + std::wstring(id);
}

const GUID* const kCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD, &GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER, &GUID_TFCAT_TIPCAP_UIELEMENTENABLED, &GUID_TFCAT_TIPCAP_COMLESS,
    &GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT, &GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT, &GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT,
};

} // namespace

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID exiting) {
    if (reason == DLL_PROCESS_ATTACH) { g_module = h; DisableThreadLibraryCalls(h); }
    if (reason == DLL_PROCESS_DETACH && !exiting) { Overlay::unregister(); UnregisterClassW(L"MiaoMiMessages", h); }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void** out) {
    *out = nullptr;
    if (clsid != kClsid) return CLASS_E_CLASSNOTAVAILABLE;
    Com<Factory> f;
    f.Attach(new Factory);
    return f->QueryInterface(iid, out);
}

STDAPI DllCanUnloadNow() { return g_refs == 0 ? S_OK : S_FALSE; }

STDAPI DllUnregisterServer() {
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Com<ITfInputProcessorProfileMgr> profiles; Com<ITfCategoryMgr> categories;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles)))) profiles->UnregisterProfile(kClsid, kLang, kProfile, 0);
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&categories))))
        for (auto c : kCategories) categories->UnregisterCategory(kClsid, *c, kClsid);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, clsidKey().c_str());
    if (SUCCEEDED(co)) CoUninitialize();
    return S_OK;
}

STDAPI DllRegisterServer() {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(g_module, path, MAX_PATH);
    if (!n || n == MAX_PATH) return E_FAIL;
    auto key = clsidKey();
    auto set = [](const std::wstring& k, const wchar_t* name, const wchar_t* value) {
        return RegSetKeyValueW(HKEY_LOCAL_MACHINE, k.c_str(), name, REG_SZ, value, DWORD((wcslen(value) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    };
    if (!set(key, nullptr, L"喵米輸入法") || !set(key + L"\\InprocServer32", nullptr, path) || !set(key + L"\\InprocServer32", L"ThreadingModel", L"Apartment")) return E_ACCESSDENIED;

    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    HRESULT hr;
    {
        Com<ITfInputProcessorProfileMgr> profiles; Com<ITfCategoryMgr> categories;
        const wchar_t name[] = L"喵米";
        hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles));
        if (SUCCEEDED(hr)) hr = profiles->RegisterProfile(kClsid, kLang, kProfile, name, (ULONG)wcslen(name), path, n, 0, nullptr, 0, TRUE, 0);
        if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&categories));
        for (auto c : kCategories) if (SUCCEEDED(hr)) hr = categories->RegisterCategory(kClsid, *c, kClsid);
    }
    if (SUCCEEDED(co)) CoUninitialize();
    if (FAILED(hr)) DllUnregisterServer();
    return hr;
}

// MARK: - 給喵米程式用

namespace {
bool read(const wchar_t* path, std::string& out) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    DWORD n = 0;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart <= 100'000'000;
    if (ok) { out.resize((size_t)size.QuadPart); ok = ReadFile(f, out.data(), (DWORD)out.size(), &n, nullptr) && n == out.size(); }
    CloseHandle(f);
    return ok;
}
}

/// 把 .cin 編成字表檔 dst（必須是新檔名）。成功回傳不同字的數量；讀不到檔案 -1、沒有可用的字碼 -2、寫入失敗 -3
extern "C" int WINAPI MiaoMiCompile(const wchar_t* src, const wchar_t* dst) {
    std::string text;
    if (!read(src, text)) return -1;
    auto bin = miaomi::compileCin(text);
    miaomi::Table t;
    if (bin.empty() || !t.load(std::make_shared<miaomi::StringBlob>(bin))) return -2;
    HANDLE f = CreateFileW(dst, GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return -3;
    DWORD n = 0;
    bool ok = WriteFile(f, bin.data(), (DWORD)bin.size(), &n, nullptr) && n == bin.size();
    CloseHandle(f);
    if (!ok) { DeleteFileW(dst); return -3; }
    return (int)t.distinctCount();
}

/// 字表檔的字數；不是可用的字表回傳 0
extern "C" int WINAPI MiaoMiCountTable(const wchar_t* path) {
    std::string text;
    miaomi::Table t;
    return read(path, text) && t.load(std::make_shared<miaomi::StringBlob>(std::move(text))) ? (int)t.distinctCount() : 0;
}
