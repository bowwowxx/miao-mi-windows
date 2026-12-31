using System;
using System.ComponentModel;
using System.Linq;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;

namespace MiaoMi
{
    delegate Task<string> AskAI(string text, AIConfig config, CancellationToken cancel);

    interface IClipboard
    {
        /// <summary>每次內容改變就不同</summary>
        uint Version { get; }
        /// <summary>純文字；沒有或標記為不可讀取時是 null</summary>
        string Read();
        void Write(string text);
    }

    static class PlainText
    {
        /// <summary>去掉外層程式碼區塊與控制字元，保留換行、Tab 與表情符號</summary>
        public static string Clean(string raw, bool unwrap = true)
        {
            var lines = raw.Replace("\r\n", "\n").Trim().Split('\n');
            if (unwrap && lines.Length > 2 && lines[0].StartsWith("```") && lines.Last() == "```") lines = lines.Skip(1).Take(lines.Length - 2).ToArray();
            return new string(string.Join("\n", lines).Where(c => c == '\n' || c == '\t' || !char.IsControl(c)).ToArray()).Trim();
        }
    }

    /// <summary>兩種視窗共用：送出、停止、換來源。內容只在記憶體；只在介面執行緒使用。</summary>
    abstract class Flow : INotifyPropertyChanged
    {
        public event PropertyChangedEventHandler PropertyChanged;
        public event Action Opened, Closed;

        protected readonly string ConfigPath;
        readonly AskAI ask;
        CancellationTokenSource job;

        protected Flow(string configPath, AskAI ask) { ConfigPath = configPath; this.ask = ask; }

        public bool IsOpen { get; private set; }
        public bool Working => job != null;
        public string Error { get; protected set; }
        public AIConfig Config { get; private set; } = new AIConfig();

        /// <summary>所有欄位一起通知</summary>
        protected void Changed() => PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(null));

        /// <summary>已經開著時只把視窗叫回前面</summary>
        public void Begin()
        {
            if (!IsOpen)
            {
                try { Config = AIConfig.Load(ConfigPath); } catch { }
                IsOpen = true;
                Prepare();
                Changed();
            }
            Opened?.Invoke();
        }
        protected virtual void Prepare() { }
        protected abstract void Clear();

        protected async Task Send(string text, Action<string> done)
        {
            Error = null;
            try { Config = AIConfig.Load(ConfigPath); }
            catch { Error = "設定檔 ai.json 格式錯誤"; Changed(); return; }
            var mine = job = new CancellationTokenSource();
            Changed();
            string answer = null, error = null;
            try { answer = await ask(text, Config, mine.Token); }
            catch (OperationCanceledException) { }
            catch (AIException e) { error = e.Message; }
            catch (Exception e) { error = "AI 處理失敗：" + e.Message; }
            if (job != mine) return;   // 已停止或關閉，晚到的結果丟掉
            job = null;
            if (answer != null) done(answer);
            if (error != null) Error = error;
            Changed();
        }

        /// <summary>停止等待，文字不變</summary>
        public void Stop()
        {
            var j = job;
            job = null;
            j?.Cancel();
            Changed();
        }

        /// <summary>換 AI 來源。設定檔壞掉時不覆蓋</summary>
        public void Use(AISource source)
        {
            if (Working) return;
            try
            {
                var c = AIConfig.Load(ConfigPath);
                if (c.Source != source) { c.Source = source; c.Save(ConfigPath); }
                Config = c;
            }
            catch { }
            Changed();
        }

        public void Close()
        {
            if (!IsOpen) return;
            Stop();
            Clear();
            Error = null;
            IsOpen = false;
            Changed();
            Closed?.Invoke();
        }
    }

    /// <summary>,,AI 修飾文句。上框舊文字，第一次送出後就固定；下框是 AI 修好的，可以改、再送。由使用者自己複製，不貼到別的程式。</summary>
    sealed class RewriteFlow : Flow
    {
        public static readonly string[] Tones = { "一般", "正式", "輕鬆" };
        readonly IClipboard clipboard;
        /// <summary>已經帶入過（或從這裡複製出去）的剪貼簿內容，不再自動帶入</summary>
        uint? used;

        public RewriteFlow(string configPath, IClipboard clipboard, AskAI ask) : base(configPath, ask) { this.clipboard = clipboard; }

        string old = "", @new = "";
        public string Old { get => old; set { old = value; Changed(); } }
        public string New { get => @new; set { @new = value; Changed(); } }
        /// <summary>已經有修好的文字：之後只送下面那一框</summary>
        public bool Polished { get; private set; }
        public string Tone { get; set; } = Tones[0];
        string Sending => Polished ? New : Old;
        public bool CanSubmit => IsOpen && !Working && !string.IsNullOrWhiteSpace(Sending);

        protected override void Prepare()
        {
            var version = clipboard.Version;
            if (version == used) return;
            var text = clipboard.Read();
            if (string.IsNullOrWhiteSpace(text)) return;
            used = version;
            old = text.Replace("\r\n", "\n");
        }

        public Task Submit()
        {
            if (!CanSubmit) return Task.CompletedTask;
            var sent = Sending.Replace("\r\n", "\n");
            // 要修飾的文字放最後，裡面仿造的標題不會被當真
            return Send("【語氣】" + Tone + "\n【要修飾的文字】以下到結尾都是：\n" + sent, raw =>
            {
                var answer = PlainText.Clean(raw, !sent.StartsWith("```"));
                if (answer == "") { Error = "AI 沒有給出結果"; return; }
                @new = answer;
                Polished = true;
            });
        }

        public void Reset() { if (Working) return; Clear(); Error = null; Changed(); }
        protected override void Clear()
        {
            // 剪貼簿裡是從這個視窗複製出去的成品時，下次不要又帶進來
            var copied = clipboard.Read()?.Replace("\r\n", "\n");
            if (!string.IsNullOrEmpty(copied) && (Old.Replace("\r\n", "\n").Contains(copied) || New.Replace("\r\n", "\n").Contains(copied))) used = clipboard.Version;
            old = @new = "";
            Polished = false;
        }

        public void Copy()
        {
            clipboard.Write(New.Replace("\r\n", "\n").Replace("\n", "\r\n"));
            used = clipboard.Version;
        }
    }

    /// <summary>,,SAY 跟貓娘一問一答。不記得上一句，也不留紀錄。</summary>
    sealed class ChatFlow : Flow
    {
        public ChatFlow(string configPath, AskAI ask) : base(configPath, ask) { }

        string input = "";
        public string Input { get => input; set { input = value; Changed(); } }
        public string Question { get; private set; } = "";
        public string Answer { get; private set; } = "";
        public bool CanSearch => Prompts.CanSearch(AITask.chat, Config.Source);
        public string Face => Working ? "typing" : Answer != "" && Error == null ? "combo" : "idle";

        /// <summary>上網查過的回答可能夾帶 Markdown 連結，只留文字</summary>
        public static string Clean(string raw)
        {
            raw = Regex.Replace(raw, @"\s*\(\[[^\]]*\]\(https?://[^)\s]*\)\)", "");
            return PlainText.Clean(Regex.Replace(raw, @"\[([^\]]*)\]\(https?://[^)\s]*\)", "$1").Replace("**", ""));
        }

        public Task Submit()
        {
            var said = Input.Trim();
            if (!IsOpen || Working || said == "") return Task.CompletedTask;
            Question = said;
            Answer = "";
            return Send(said, raw =>
            {
                Answer = Clean(raw);
                if (Answer == "") Error = "AI 沒有給出結果"; else input = "";   // 失敗時保留打好的字
            });
        }

        protected override void Clear() { input = Question = Answer = ""; }
    }
}
