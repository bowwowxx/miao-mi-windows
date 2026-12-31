#pragma once
// 設定、字表與喵米程式的連線。輸入法只讀檔，不寫檔、不連網。
#include "common.h"
#include "engine.h"
#include "keys.h"

struct Settings {
    std::wstring table;            // ime 資料夾裡的字表檔名
    bool coach = true, shiftToggle = true, activateToast = true, mascot = true, horizontal = false, fixed = false, bold = false;
    int fontSize = 16, fixedFontSize = 18, adopted = 0;
    int fixedX = -1, fixedY = -1;  // 拖曳後的位置（可用範圍的千分比），-1＝預設
    miaomi::Key toggleKey;
};

/// 一份讀好的設定與字表。改變時整份替換，用到舊的地方不受影響
struct Snapshot {
    Settings settings;
    std::shared_ptr<const miaomi::Table> table;
};

namespace shared {
/// 設定檔有變動才重讀；force＝連字表一起重讀
std::shared_ptr<const Snapshot> current(bool check = false, bool force = false);
const miaomi::Zhuyin& zhuyin();
const miaomi::Converter& converter();
/// DLL 裡的資料資源
std::string_view resource(int id);

enum class Reply { ok, unknown, offline };
/// 送訊號給喵米程式（只有代號與數字，不含打字內容）。在背景執行，結果以 message 送回 hwnd，wParam＝Reply
void send(const std::string& text, HWND hwnd = nullptr, UINT message = 0);
}
