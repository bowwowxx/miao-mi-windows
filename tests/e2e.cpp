// 端對端測試：真的註冊、啟用喵米，再模擬鍵盤打進輸入框。
// 用法：e2e <MiaoMi.dll> <輸出資料夾>（MiaoMi.dll 要先以 regsvr32 註冊）
#include "../ime/common.h"
#include <richedit.h>
#include <cstdio>
#include <fstream>
#include <algorithm>
#include <tuple>

static int passed = 0, failed = 0;
static std::string narrow(const std::wstring& w) {
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), (int)s.size(), nullptr, nullptr);
    return s;
}
static void check(const std::wstring& got, const std::wstring& want, const char* what) {
    if (got == want) { passed++; std::printf("  ok %s\n", what); }
    else { failed++; std::printf("X %s: got [%s] want [%s]\n", what, narrow(got).c_str(), narrow(want).c_str()); }
    std::fflush(stdout);
}
static void pump(int ms) {
    DWORD end = GetTickCount() + ms;
    MSG m;
    do {
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 5, QS_ALLINPUT);
    } while ((int)(end - GetTickCount()) > 0);
}
static void press(WORD vk, bool shift = false) {
    INPUT in[4]{};
    int n = 0;
    auto add = [&](WORD v, DWORD flags) { in[n].type = INPUT_KEYBOARD; in[n].ki.wVk = v; in[n].ki.wScan = (WORD)MapVirtualKeyW(v, MAPVK_VK_TO_VSC); in[n++].ki.dwFlags = flags; };
    if (shift) add(VK_SHIFT, 0);
    add(vk, 0); add(vk, KEYEVENTF_KEYUP);
    if (shift) add(VK_SHIFT, KEYEVENTF_KEYUP);
    SendInput(n, in, sizeof(INPUT));
    pump(30);
}
static void type(const char* s) {
    for (; *s; s++) {
        char c = *s;
        press(c >= 'a' && c <= 'z' ? WORD(c - 32) : c == ',' ? WORD(VK_OEM_COMMA) : c == '-' ? WORD(VK_OEM_MINUS) : WORD(c));
    }
}
static std::wstring text(HWND h) {
    std::wstring s(GetWindowTextLengthW(h) + 1, 0);
    s.resize(GetWindowTextW(h, s.data(), (int)s.size()));
    return s;
}
/// 螢幕截圖存成 BMP
static void shot(const std::wstring& path) {
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    HDC s = GetDC(nullptr), dc = CreateCompatibleDC(s);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits;
    HBITMAP b = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    SelectObject(dc, b);
    BitBlt(dc, 0, 0, w, h, s, 0, 0, SRCCOPY | CAPTUREBLT);
    BITMAPFILEHEADER f{0x4D42, DWORD(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER) + w * h * 4), 0, 0, sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
    std::ofstream o(path.c_str(), std::ios::binary);
    o.write((char*)&f, sizeof f); o.write((char*)&bi.bmiHeader, sizeof bi.bmiHeader); o.write((char*)bits, w * h * 4);
    DeleteObject(b); DeleteDC(dc); ReleaseDC(nullptr, s);
}
static HWND overlay() {
    HWND found = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), [](HWND h, LPARAM p) -> BOOL {
        wchar_t c[64]; GetClassNameW(h, c, 64);
        if (!wcscmp(c, L"MiaoMiOverlay") && IsWindowVisible(h) && !(GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT)) { *(HWND*)p = h; return FALSE; }
        return TRUE;
    }, (LPARAM)&found);
    return found;
}

static void run(HWND box, HWND other, const char* name, const std::wstring& out) {
    std::printf("== %s\n", name);
    auto clear = [&] { SetWindowTextW(box, L""); SetFocus(box); pump(80); };
    clear();
    type("ab "); check(text(box), L"好", "空白送字");
    clear(); type("ab"); pump(100);
    HWND panel = overlay();
    check(panel ? L"1" : L"0", L"1", "選字窗出現");
    if (panel) {
        RECT p, b; GetWindowRect(panel, &p); GetWindowRect(box, &b);
        check(p.top >= b.top && p.top < b.top + 200 && p.left >= b.left - 4 && p.left < b.left + 200 ? L"1" : L"0", L"1", "選字窗在游標旁邊");
    }
    shot(out + L"\\screen-" + std::wstring(name, name + strlen(name)) + L".bmp");
    type("2"); check(text(box), L"妤", "數字選字");
    check(overlay() ? L"1" : L"0", L"0", "送字後選字窗關閉");
    clear(); type("abv"); check(text(box), L"妤", "V 選字");
    clear(); type("ab"); press(VK_BACK); press(VK_BACK); check(text(box), L"", "退格清掉組字");
    clear(); type("ab"); press(VK_ESCAPE); check(text(box), L"", "Esc 取消");
    clear(); type("hello 12-"); check(text(box), L"hello12-", "英文、數字與標點");
    clear(); type("ab-"); check(text(box), L"好-", "標點先送字");
    clear(); press('A', true); check(text(box), L"a", "Shift 加字母");
    clear(); type("z "); check(text(box), L"\U0002000B", "擴充區漢字");
    clear(); type("xx "); check(text(box), L"\U0001F600", "擴充表");
    clear(); type("d "); check(text(box), L"臺灣大學", "多字詞");
    clear(); type(",,ts "); type("d "); type(",,t "); check(text(box), L"台湾大学", "繁轉簡");
    clear(); type("ab ab"); SetFocus(other); pump(150); check(text(box), L"好好", "換輸入框時送出第一個字");
    clear(); type("cccc "); type("ab "); press(VK_SHIFT); type("ab"); press(VK_SHIFT); type("ab "); check(text(box), L"中好ab好", "單按 Shift 切換中英");
    // 選取文字時打指令，選取的內容要留著
    clear(); type("ab ab ab "); SendMessageW(box, EM_SETSEL, 0, 2); pump(50);
    type(",,c "); check(text(box), L"好好好", "選取文字時打指令不會刪掉選取內容");
    clear(); type("ab "); SendMessageW(box, EM_SETSEL, 0, 1); pump(50); type("ab "); check(text(box), L"好", "選取後打字會取代");
    if (HWND p = (clear(), type("ab"), pump(80), overlay())) {
        RECT r; GetWindowRect(p, &r);
        PostMessageW(p, WM_LBUTTONDOWN, 0, MAKELPARAM(20, (r.bottom - r.top) * 3 / 4)); PostMessageW(p, WM_LBUTTONUP, 0, MAKELPARAM(20, (r.bottom - r.top) * 3 / 4));
        pump(150); check(text(box), L"子", "滑鼠點選第四個");
    }
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        const wchar_t s[] = L"台湾 发展";
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof s); memcpy(GlobalLock(g), s, sizeof s); GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g); CloseClipboard();
        clear(); type(",,vt "); pump(400); check(text(box), L"臺灣 發展", "貼上並轉成繁體");
    }
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) return 2;
    bool link = argc > 3;   // 第三個參數：喵米程式已經在執行，測試兩邊的連線
    SetConsoleOutputCP(CP_UTF8);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::wstring out = argv[2];
    CreateDirectoryW(out.c_str(), nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) { std::printf("X 載入 DLL 失敗 %lu\n", GetLastError()); return 1; }
    auto preview = (HRESULT(*)(const wchar_t*))GetProcAddress(dll, "MiaoMiRenderPreview");
    HRESULT hr = preview((out + L"\\preview.png").c_str());
    check(SUCCEEDED(hr) ? L"ok" : std::to_wstring(hr), L"ok", "畫出選字窗與貓娘");

    // 自製字表，放進目前使用者的資料夾
    wchar_t home[MAX_PATH];
    GetEnvironmentVariableW(L"USERPROFILE", home, MAX_PATH);
    std::wstring base = std::wstring(home) + L"\\AppData\\Local\\MiaoMi", dir = base + L"\\ime";
    for (auto& d : {base, dir, dir + L"\\tables"}) CreateDirectoryW(d.c_str(), nullptr);
    auto write = [](const std::wstring& p, const std::string& s) { std::ofstream(p.c_str(), std::ios::binary) << s; };
    write(out + L"\\test.cin", "%selkey 1234567890\n%chardef begin\nab 好\nab 妤\nab 女\nab 子\nab 孑\nabcd 難\ncccc 中\nd 臺灣大學\nz \U0002000B\n, ，\n%chardef end\n");
    write(dir + L"\\tables\\test.txt", "xx\t\U0001F600\n");
    DeleteFileW((dir + L"\\liu-test.bin").c_str());
    auto compile = (int(WINAPI*)(const wchar_t*, const wchar_t*))GetProcAddress(dll, "MiaoMiCompile");
    check(std::to_wstring(compile((out + L"\\test.cin").c_str(), (dir + L"\\liu-test.bin").c_str())), L"10", "編譯字表");
    write(dir + L"\\settings.txt", "table=liu-test.bin\n");

    LoadLibraryW(L"msftedit.dll");
    HWND win = CreateWindowExW(WS_EX_TOPMOST, L"#32770", L"MiaoMi e2e", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 60, 60, 700, 600, nullptr, nullptr, nullptr, nullptr);
    auto child = [&](const wchar_t* cls, int y, DWORD extra) {
        HWND h = CreateWindowExW(WS_EX_CLIENTEDGE, cls, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | extra, 10, y, 640, 130, win, nullptr, nullptr, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
        return h;
    };
    HWND edit = child(L"EDIT", 10, ES_MULTILINE), rich = child(MSFTEDIT_CLASS, 145, ES_MULTILINE), secret = child(L"EDIT", 415, ES_PASSWORD);
    HWND tsf = child(MSFTEDIT_CLASS, 280, ES_MULTILINE);   // 直接支援 TSF，Word 與瀏覽器也是走這條路
    SendMessageW(tsf, EM_SETEDITSTYLE, SES_USECTF, SES_USECTF);
    SetForegroundWindow(win); SetFocus(edit); pump(500);
    std::printf("前景視窗 %s\n", GetForegroundWindow() == win ? "是" : "不是");

    Com<ITfInputProcessorProfileMgr> profiles;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&profiles));
    if (SUCCEEDED(hr)) hr = profiles->ActivateProfile(TF_PROFILETYPE_INPUTPROCESSOR, kLang, kClsid, kProfile, nullptr, TF_IPPMF_FORSESSION | TF_IPPMF_ENABLEPROFILE | TF_IPPMF_DONTCARECURRENTINPUTLANGUAGE);
    check(SUCCEEDED(hr) ? L"ok" : std::to_wstring(hr), L"ok", "啟用喵米");
    pump(1500);

    if (link) {
        std::printf("== 與喵米程式連線\n");
        auto appears = [&](const wchar_t* title) { DWORD t = GetTickCount(); for (int i = 0; i < 200; i++) { if (HWND h = FindWindowW(nullptr, title); h && IsWindowVisible(h)) { std::printf("    %lu ms\n", GetTickCount() - t); return true; } pump(50); } return false; };
        for (auto& [command, title, file] : {std::tuple{",,ai ", L"喵米：修飾文句", L"rewrite"}, {",,say ", L"喵米：聊天", L"chat"}, {",,h ", L"喵米設定", L"about"}}) {
            SetForegroundWindow(win); SetFocus(edit); pump(300); SetWindowTextW(edit, L"");
            type(command);
            check(appears(title) ? L"1" : L"0", L"1", command);
            pump(700); shot(out + L"\\app-" + file + L".bmp");
            check(text(edit), L"", "指令不會留在文件裡");
        }
        std::printf("通過 %d，失敗 %d\n", passed, failed);
        return failed ? 1 : 0;
    }
    run(edit, rich, "edit", out);
    run(rich, edit, "richedit", out);
    run(tsf, edit, "tsf", out);

    std::printf("== 密碼欄\n");
    SetFocus(secret); pump(200); type("ab "); check(text(secret), L"ab ", "密碼欄不處理");

    std::printf("== 固定在螢幕下方、拆碼教練\n");
    write(dir + L"\\settings.txt", "table=liu-test.bin\nfixed=1\nbold=1\n");
    Sleep(50);
    SetFocus(edit); pump(100); SetWindowTextW(edit, L""); SetFocus(rich); pump(100); SetFocus(edit); pump(100);
    type("ab"); pump(150); shot(out + L"\\screen-fixed.bmp");
    if (HWND p = overlay()) { RECT r; GetWindowRect(p, &r); check(r.top > GetSystemMetrics(SM_CYSCREEN) / 2 ? L"1" : L"0", L"1", "選字窗在螢幕下方"); } else check(L"0", L"1", "固定選字窗出現");
    press(VK_ESCAPE);

    DestroyWindow(win);
    pump(200);
    std::printf("通過 %d，失敗 %d\n", passed, failed);
    return failed ? 1 : 0;
}
