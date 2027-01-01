# 喵米 for Windows

嘸蝦米輸入法，[喵米 Mac 版](https://github.com/bowwowxx/miao-mi)的 Windows 版本。打字規則從 Mac 版翻寫成 C++，Windows 的部分重新寫過，沒有使用其他 Windows 輸入法的程式碼。

支援 64 位元的 Windows 10（1809 以後）與 Windows 11；32 位元的程式裡也能打字。

**Mac 版**：[miao-mi](https://github.com/bowwowxx/miao-mi)（[下載](https://github.com/bowwowxx/miao-mi/releases)）

不含字表，請自備 `liu.cin`。

## 安裝

1. 到 [Releases](../../releases) 下載 `MiaoMi-x.y.z-Setup.exe` 並執行。
2. 安裝檔沒有付費的簽章，Windows 會說「不明的發行者」：按「其他資訊」→「仍要執行」。
3. 裝好會打開喵米設定，按「匯入⋯」選 `liu.cin`。
4. 按 Win＋空白鍵切換到喵米，開始打字。

清單裡沒有喵米時，在設定的「輸入」按「加入⋯」。更新時直接執行新版安裝檔，字表與設定會保留；已經開著的程式要重新開啟才會用到新版。

## 打字

| 按鍵 | 作用 |
|---|---|
| 空白鍵 | 送出第一個字 |
| 數字鍵 | 選字；V／R／S／F 選第 2～5 個字 |
| Shift | 單按切換中文／英文 |
| `*`（Shift＋8） | 代替不確定的碼 |
| Esc | 取消 |

| 指令（打完按空白鍵） | 作用 |
|---|---|
| `,,AI` | 修飾文句。先複製文字，會自動帶入 |
| `,,SAY` | 跟貓娘聊天 |
| `,,ZH`、`,,TO` | 用注音查嘸蝦米碼、找同音字，Esc 離開 |
| `,,T`、`,,S` | 繁體、簡體 |
| `,,TS`、`,,ST` | 打繁出簡、打簡出繁 |
| `,,V`、`,,VT`、`,,VS` | 貼上純文字；同時轉成繁體、簡體 |
| `,,C`、`,,RL`、`,,H` | 目前模式、重載字表、說明 |

沒有 Mac 版的 `,,SH`（問終端機指令）與 `,,CM`（寫 commit message）：在 Windows 比較少用，也有很多專門的軟體。

## AI

在設定的「小幫手」選來源：

- **Claude**、**Codex**：先安裝並登入各自的指令（`claude` 或 `codex`）。文字會送到該公司。
- **自架模型**（GB10）：選「GB10」後，填 OpenAI 相容的位址與模型名稱。連不到時只會提示，不會改送雲端。

<img src="docs/images/settings.png" width="420" alt="喵米設定的小幫手頁：AI 來源選 GB10，填位址與模型">

打 `,,SAY` 就能跟貓娘聊天：

<img src="docs/images/chat.png" width="420" alt="跟貓娘聊天的視窗">

## 自訂

都在 `%LOCALAPPDATA%\MiaoMi`：

- `commands.json`：自訂 `,,` 指令。`open` 打開程式或網址，`shell` 執行 PowerShell。
  ```json
  {
    "cs": { "type": "open", "app": "ms-screenclip:" },
    "np": { "type": "open", "app": "notepad.exe" }
  }
  ```
- `ime\tables\*.txt`：擴充表，每行「編碼、Tab、內容」。改完打 `,,RL`。

## 隱私

輸入法本身不連網，也不記錄打了什麼。密碼欄會停用。只有 `,,AI` 與 `,,SAY` 會把視窗裡的文字交給你選的 AI。

## 開發

`core/` 是不依賴 Windows 的打字邏輯，`ime/` 是輸入法（TSF），`app/` 是設定與小幫手。推上 GitHub 後會自動編譯、測試，並做出安裝檔（`.github/workflows/build.yml`）。核心測試在 Mac 也能跑：

```bash
cmake -B build && cmake --build build && ctest --test-dir build
```

## 授權

MIT。打字規則從喵米 Mac 版翻寫成 C++，Mac 版衍生自 [OhMyBias](https://github.com/plateaukao/ohmybias)（MIT，見 [LICENSE](LICENSE)）；注音對照來自威注音（MIT），繁簡對照來自 OpenCC（Apache 2.0），字頻來自萌典（CC0）。
