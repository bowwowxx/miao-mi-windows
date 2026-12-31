#include "shared.h"
#include "resource.h"
#include "text.h"
#include <sddl.h>
#include <mutex>

std::wstring wide(const std::string& s) {
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), (int)w.size());
    return w;
}
std::string utf8(const std::wstring& w) {
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr);
    return s;
}

namespace shared {

namespace {

const std::wstring& userSid() {
    static const std::wstring sid = [] {
        std::wstring out;
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return out;
        alignas(TOKEN_USER) BYTE buf[256];
        DWORD n = 0;
        wchar_t* text = nullptr;
        if (GetTokenInformation(token, TokenUser, buf, sizeof buf, &n) && ConvertSidToStringSidW(((TOKEN_USER*)buf)->User.Sid, &text)) {
            out = text;
            LocalFree(text);
        }
        CloseHandle(token);
        return out;
    }();
    return sid;
}

/// 使用者資料夾裡的 AppData\Local\MiaoMi\ime。
/// 商店 app 的 AppData 會被系統轉到別處，所以從登錄檔查真正的使用者資料夾
const std::wstring& dataDir() {
    static const std::wstring dir = [] {
        wchar_t path[MAX_PATH] = L"";
        DWORD size = sizeof path;
        auto key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\" + userSid();
        if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"ProfileImagePath", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, path, &size))
            GetEnvironmentVariableW(L"USERPROFILE", path, MAX_PATH);
        return std::wstring(path) + L"\\AppData\\Local\\MiaoMi\\ime\\";
    }();
    return dir;
}

struct FileBlob : miaomi::Blob {
    HANDLE map = nullptr;
    const char* data = nullptr;
    size_t size = 0;
    std::string_view view() const override { return {data, size}; }
    ~FileBlob() override { if (data) UnmapViewOfFile(data); if (map) CloseHandle(map); }
};

std::shared_ptr<FileBlob> open(const std::wstring& path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    auto b = std::make_shared<FileBlob>();
    LARGE_INTEGER size{};
    if (GetFileSizeEx(f, &size) && size.QuadPart > 0 && size.QuadPart < 200'000'000 && (b->map = CreateFileMappingW(f, nullptr, PAGE_READONLY, 0, 0, nullptr))) {
        b->data = (const char*)MapViewOfFile(b->map, FILE_MAP_READ, 0, 0, 0);
        b->size = b->data ? (size_t)size.QuadPart : 0;
    }
    CloseHandle(f);
    return b->data ? b : nullptr;
}

uint64_t modified(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return 0;
    return (uint64_t)d.ftLastWriteTime.dwHighDateTime << 32 | d.ftLastWriteTime.dwLowDateTime;
}

Settings parse(const std::string& text) {
    Settings s;
    miaomi::eachLine(text, [&](std::string_view line) {
        size_t eq = line.find('=');
        if (eq == line.npos) return;
        auto key = line.substr(0, eq);
        std::string value(line.substr(eq + 1));
        int n = std::atoi(value.c_str());
        auto size = [&](int hi) { return n >= 10 && n <= hi ? n : 16; };
        if (key == "table") { if (value.find_first_of("\\/:") == value.npos) s.table = wide(value); }
        else if (key == "coach") s.coach = n;
        else if (key == "shiftToggle") s.shiftToggle = n;
        else if (key == "activateToast") s.activateToast = n;
        else if (key == "mascot") s.mascot = n;
        else if (key == "horizontal") s.horizontal = n;
        else if (key == "fixed") s.fixed = n;
        else if (key == "bold") s.bold = n;
        else if (key == "fontSize") s.fontSize = size(30);
        else if (key == "fixedFontSize") s.fixedFontSize = size(48);
        else if (key == "adopted") s.adopted = n;
        else if (key == "fixedX") s.fixedX = n;
        else if (key == "fixedY") s.fixedY = n;
        else if (key == "toggleKey") {   // vk 加上修飾鍵：256＝Shift、512＝Ctrl、1024＝Alt、2048＝Win
            s.toggleKey = {n & 255, (n & 256) != 0, (n & 512) != 0, (n & 1024) != 0, (n & 2048) != 0};
        }
    });
    return s;
}

std::shared_ptr<const miaomi::Table> loadTable(const std::wstring& name) {
    auto t = std::make_shared<miaomi::Table>();
    if (!name.empty()) t->load(open(dataDir() + name));
    WIN32_FIND_DATAW f;
    std::vector<std::wstring> files;
    HANDLE h = FindFirstFileW((dataDir() + L"tables\\*.txt").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE) {
        do files.push_back(f.cFileName); while (FindNextFileW(h, &f));
        FindClose(h);
    }
    for (auto& n : files) if (auto b = open(dataDir() + L"tables\\" + n)) t->addExtra(b->view());
    return t;
}

std::mutex g_lock;
std::shared_ptr<const Snapshot> g_current;
uint64_t g_time = 0;

} // namespace

std::shared_ptr<const Snapshot> current(bool check, bool force) {
    std::lock_guard guard(g_lock);
    if (g_current && !check && !force) return g_current;
    auto path = dataDir() + L"settings.txt";
    auto time = modified(path);
    if (g_current && !force && time == g_time) return g_current;
    g_time = time;
    auto next = std::make_shared<Snapshot>();
    if (auto b = open(path)) next->settings = parse(std::string(b->view()));
    // 匯入字表或擴充表時，喵米程式會換掉 table 的檔名，所以檔名相同就不必重讀
    next->table = g_current && !force && g_current->settings.table == next->settings.table ? g_current->table : loadTable(next->settings.table);
    return g_current = next;
}

std::string_view resource(int id) {
    HRSRC r = FindResourceW(g_module, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL h = r ? LoadResource(g_module, r) : nullptr;
    return h ? std::string_view((const char*)LockResource(h), SizeofResource(g_module, r)) : std::string_view{};
}

const miaomi::Zhuyin& zhuyin() { static const miaomi::Zhuyin z(resource(IDR_ZHUYIN)); return z; }
const miaomi::Converter& converter() { static const miaomi::Converter c(resource(IDR_CONVERT)); return c; }

// MARK: - 連線

namespace {
struct Message { std::string text; HWND hwnd; UINT message; };

DWORD WINAPI sendThread(void* p) {
    std::unique_ptr<Message> m((Message*)p);
    // 自訂指令會執行程式，走另一條低權限程式打不開的管道
    auto name = L"\\\\.\\pipe\\MiaoMi-" + userSid() + (m->text.starts_with("run ") ? L"-run" : L"");
    char reply[8] = "";
    DWORD n = 0;
    BOOL ok = CallNamedPipeW(name.c_str(), m->text.data(), (DWORD)m->text.size(), reply, sizeof reply, &n, 1000);
    Reply r = !ok ? Reply::offline : std::string_view(reply, n) == "ok" ? Reply::ok : Reply::unknown;
    if (m->hwnd) PostMessageW(m->hwnd, m->message, (WPARAM)r, 0);
    m.reset();
    g_refs--;
    FreeLibraryAndExitThread(g_module, 0);
}
} // namespace

void send(const std::string& text, HWND hwnd, UINT message) {
    HMODULE self;   // 執行緒結束前 DLL 不能被卸載
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)&g_refs, &self)) return;
    g_refs++;
    auto m = new Message{text, hwnd, message};
    if (HANDLE t = CreateThread(nullptr, 0, sendThread, m, 0, nullptr)) { CloseHandle(t); return; }
    delete m;
    g_refs--;
    FreeLibrary(self);
}

} // namespace shared
