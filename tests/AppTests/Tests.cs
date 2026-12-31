// 喵米程式的測試。用法：AppTests <MiaoMi.dll 所在資料夾> <圖片輸出資料夾>
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace MiaoMi
{
    static class Tests
    {
        static int passed, failed;
        static void Check(bool ok, string what) { if (ok) passed++; else { failed++; Console.WriteLine("✗ " + what); } }
        static string temp;
        static string NewDir() { var d = Path.Combine(temp, Guid.NewGuid().ToString("N")); Directory.CreateDirectory(d); return d; }

        /// <summary>在介面執行緒等工作完成</summary>
        static T Wait<T>(Func<Task<T>> start)
        {
            var t = start();
            var frame = new DispatcherFrame();
            t.ContinueWith(_ => frame.Continue = false, TaskScheduler.Default);
            if (!t.IsCompleted) Dispatcher.PushFrame(frame);
            return t.GetAwaiter().GetResult();
        }
        static void Pump() => Wait(async () => { await Task.Delay(30); return 0; });

        [STAThread]
        static int Main(string[] args)
        {
            Console.OutputEncoding = new UTF8Encoding(false);
            temp = Path.Combine(Path.GetTempPath(), "miaomi-tests-" + Guid.NewGuid().ToString("N"));
            Paths.Root = Path.Combine(temp, "data");
            Directory.CreateDirectory(Path.GetDirectoryName(Paths.Dll));
            foreach (var f in Directory.GetFiles(args[0], "MiaoMi.dll")) File.Copy(f, Paths.Dll, true);
            new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            SynchronizationContext.SetSynchronizationContext(new DispatcherSynchronizationContext());
            foreach (var test in new Action[] { TestSettings, TestImport, TestConfig, TestCommand, TestLocal, TestRewrite, TestChat, TestPipe, TestCustomCommands, TestShortcut, () => Render(args[1]) })
            {
                var watch = Stopwatch.StartNew();
                try { test(); } catch (Exception e) { failed++; Console.WriteLine("✗ 例外：" + e); }
                Console.WriteLine($"{test.Method.Name} {watch.ElapsedMilliseconds} ms");
            }
            Console.WriteLine($"通過 {passed}，失敗 {failed}");
            try { Directory.Delete(temp, true); } catch (Exception) { }
            return failed == 0 ? 0 : 1;
        }

        static void TestSettings()
        {
            Paths.Create(); Paths.Create();
            var rules = new DirectoryInfo(Paths.Ime).GetAccessControl().GetAccessRules(true, false, typeof(System.Security.Principal.SecurityIdentifier));
            Check(rules.Cast<System.Security.AccessControl.FileSystemAccessRule>().Any(r => r.IdentityReference.Value == "S-1-15-2-1"), "商店 app 能讀 ime 資料夾");
            Check(new DirectoryInfo(Paths.Root).GetAccessControl().GetAccessRules(true, true, typeof(System.Security.Principal.SecurityIdentifier)).Cast<System.Security.AccessControl.FileSystemAccessRule>().All(r => r.IdentityReference.Value != "S-1-15-2-1"), "但讀不到 AI 設定");
            var s = Settings.Load();
            Check(s.Coach && s.Mascot && s.FontSize == 16 && !s.HasTable, "預設值");
            s.Coach = false; s.FontSize = 20; s.Fixed = true; s.FontSize = 30; s.AddCounts(2, 0); s.AddCounts(1, 1); s.MoveFixed(300, 2000);
            var t = Settings.Load();
            Check(!t.Coach && t.Fixed && t.FontSize == 30 && t.Hints == 3 && t.Adopted == 1, "存取一致");
            Check(File.ReadAllText(Paths.Settings).Contains("fixedY=1000\n"), "位置限制在範圍內");
            t.Fixed = false;
            Check(t.FontSize == 20 && File.ReadAllText(Paths.Settings).Contains("fixedX=-1\n"), "兩種位置各記字級，換位置時清掉拖曳位置");
            t.ResetCounts(); Check(Settings.Load().Hints == 0, "歸零");
            Check(Directory.GetFiles(Paths.Ime, "*.tmp").Length == 0, "不留暫存檔");
        }

        static void TestImport()
        {
            var s = Settings.Load();
            var dir = NewDir();
            string cin = Path.Combine(dir, "字表.cin"), bad = Path.Combine(dir, "bad.cin"), ext = Path.Combine(dir, "表情.txt");
            File.WriteAllText(cin, "%chardef begin\nab 好\nabc 好\nc 天\n%chardef end\n");
            Check(TableImporter.ImportCin(cin, s) == 2 && s.HasTable, "匯入字表");
            var first = s.Table;
            void Fails(Action a, string what) { try { a(); Check(false, what); } catch (ImportException) { Check(s.Table == first && s.HasTable, what); } }
            File.WriteAllBytes(bad, Encoding.GetEncoding(950).GetBytes("%chardef begin\nab 好\n%chardef end\n"));
            Fails(() => TableImporter.ImportCin(bad, s), "Big5 要說明失敗，原本的不變");
            Fails(() => TableImporter.ImportCin(Path.Combine(dir, "沒有.cin"), s), "檔案不存在");
            File.WriteAllText(ext, "沒有 tab"); Fails(() => TableImporter.ImportExtension(ext, s), "擴充表格式不對");
            File.WriteAllText(ext, "# 註解\nxx\t😀\n"); TableImporter.ImportExtension(ext, s);
            Check(s.HasTable && s.Table != first && File.Exists(Path.Combine(Paths.Tables, "表情.txt")), "匯入擴充表會換字表檔名，輸入法才會重讀");
            Check(Directory.GetFiles(Paths.Ime, "liu-*.bin").Length == 1, "清掉舊字表");
            using (File.Open(Path.Combine(Paths.Ime, s.Table), FileMode.Open, FileAccess.Read, FileShare.Read)) TableImporter.ImportCin(cin, s);
            Check(s.HasTable && Directory.GetFiles(Paths.Ime, "liu-*.bin").Length == 2, "舊字表還在使用時也能匯入");
        }

        static void TestConfig()
        {
            var path = Path.Combine(NewDir(), "ai.json");
            var c = AIConfig.Load(path);
            Check(c.Source == AISource.claude && c.LocalURL == "", "預設 Claude，不寫死自架位址");
            c.Source = AISource.local; c.LocalURL = "http://x:1/v1"; c.LocalModel = "引號\"\\"; c.Save(path);
            var d = AIConfig.Load(path); Check(d.Source == AISource.local && d.LocalURL == c.LocalURL && d.LocalModel == c.LocalModel, "存取一致");
            File.WriteAllText(path, "{\"source\":\"codex\"}"); Check(AIConfig.Load(path).Source == AISource.codex && AIConfig.Load(path).Timeout == 30, "缺少的欄位用預設值");
            foreach (var broken in new[] { "{壞", "[]", "{\"source\":\"別的\"}", "{\"localURL\":3}" }) { File.WriteAllText(path, broken); try { AIConfig.Load(path); Check(false, "壞檔要回報"); } catch (Exception) { passed++; } }

            var old = CliSettings.Home; var home = CliSettings.Home = NewDir();
            Check(CliSettings.ClaudeModel == "" && CliSettings.CodexModel == "", "沒有設定檔");
            Directory.CreateDirectory(home + @"\.claude"); Directory.CreateDirectory(home + @"\.codex");
            File.WriteAllText(home + @"\.claude\settings.json", "{\"model\":\"opus[1m]\"}");
            File.WriteAllText(home + @"\.codex\config.toml", "# model = \"舊的\"\nmodel_provider = \"p\"\nmodel = \"m-1\" # 註解\n[profiles.a]\nmodel = \"m-2\"\n");
            Check(CliSettings.ClaudeModel == "opus[1m]" && CliSettings.CodexModel == "m-1", "跟著 Claude Code 與 Codex 的模型");
            Check(CliSettings.Safe("a & calc") == "" && CliSettings.Safe("x\"y") == "", "模型名稱不可夾帶指令");
            CliSettings.Home = old;
        }

        /// <summary>假的 AI 指令：一支真的 exe（用系統的 PowerShell 編譯）會更像，但批次檔剛好就是 npm 的安裝方式</summary>
        static string Script(string body)
        {
            var p = Path.Combine(NewDir(), "fake.cmd");
            File.WriteAllText(p, "@echo off\r\nchcp 65001 >nul\r\n" + body + "\r\n", new UTF8Encoding(false));
            return p;
        }
        static (string, string) Run(AIConfig c, string text = "原文", AITask task = AITask.rewrite)
        {
            try { return (Wait(() => AIRunner.Run(task, text, c, CancellationToken.None)), null); }
            catch (AIException e) { return (null, e.Message); }
        }
        static AIConfig Claude(string body, double timeout = 10) => new AIConfig { ClaudePath = Script(body), Timeout = timeout };

        static void TestCommand()
        {
            var echo = "powershell -NoProfile -Command \"$i=[Console]::OpenStandardInput();$o=[Console]::OpenStandardOutput();$i.CopyTo($o)\"";
            Check(Run(Claude(echo)).Item1 == "原文", "文字由 stdin 傳入");
            Check(Run(Claude(echo), "  原文\n").Item1 == "  原文\n", "保留頭尾空白");
            var longText = new string('長', 19000);
            Check(Run(Claude(echo), longText).Item1 == longText, "長文字不會卡住");
            Check(Run(Claude(echo), new string('長', 20001)).Item2.Contains("太長"), "太長");
            Check(Run(Claude("exit /b 0")).Item2 == "AI 沒有給出結果", "沒有結果");
            Check(Run(Claude("echo Please run /login\r\nexit /b 1")).Item2.Contains("尚未登入"), "沒登入");
            Check(Run(Claude("echo 壞了 1>&2\r\nexit /b 3")).Item2 == "AI 處理失敗：壞了", "其他錯誤附上訊息");
            Check(Run(new AIConfig { Source = AISource.codex, CodexPath = @"C:\nope\codex.exe" }).Item2.Contains("找不到 codex"), "沒安裝");

            var dump = "echo %*\r\ncd\r\ndir /b";
            foreach (var source in new[] { AISource.claude, AISource.codex })
            {
                var fake = Script(dump);
                var c = new AIConfig { Source = source, ClaudePath = fake, CodexPath = fake };
                var rewrite = Run(c, "機密內容").Item1; var chat = Run(c, "機密內容", AITask.chat).Item1;
                Check(!rewrite.Contains("機密內容") && !chat.Contains("機密內容"), source + " 的參數不含文字");
                Check(rewrite.Contains("不要使用任何工具") && chat.Contains("你是「喵米」") && chat.Contains("年"), source + " 收到完整提示詞");
                Check(chat.ToLower().Contains("search") && !rewrite.ToLower().Contains("search"), source + " 只有聊天能上網");
                if (source == AISource.claude) Check(rewrite.Contains("--tools \"\""), "Claude 關掉所有工具");
            }

            var mark = Path.Combine(NewDir(), "done");
            var watch = Stopwatch.StartNew();
            Check(Run(Claude($"ping -n 4 127.0.0.1 >nul\r\necho x > \"{mark}\"", 1)).Item2 == "等太久沒有回應" && watch.ElapsedMilliseconds < 3000, "逾時立即回報");
            Thread.Sleep(3500);
            Check(!File.Exists(mark), "逾時後連同子程式一起結束");
            Check(!Directory.GetDirectories(Path.GetTempPath(), "miaomi-*").Any(d => !d.Contains("tests") && Directory.GetCreationTime(d) > DateTime.Now.AddMinutes(-1)), "不留暫存資料夾");

            var dir = NewDir(); File.WriteAllText(Path.Combine(dir, "claude.cmd"), "");
            Check(AIRunner.FindCommand("claude", "", new[] { @"C:\nope", "壞|路徑", dir }) == Path.Combine(dir, "claude.cmd"), "自動尋找");
            Check(AIRunner.FindCommand("claude", @"C:\nope\claude.exe", new[] { dir }) == null, "指定的路徑不存在就回報，不偷換");
            Check(AIRunner.Quote("a b\\") == "\"a b\\\\\"" && AIRunner.Quote("a\"b") == "\"a\\\"b\"" && AIRunner.Quote("") == "\"\"" && AIRunner.Quote("a\\b") == "a\\b", "參數引號");
        }

        static void TestLocal()
        {
            var c = new AIConfig { Source = AISource.local, Timeout = 2 };
            Check(Run(c).Item2.Contains("還沒設定"), "沒設位址");
            var server = new HttpListener();
            int port = 18765;
            server.Prefixes.Add($"http://localhost:{port}/"); server.Start();
            string sent = null, url = null, reply = "{\"choices\":[{\"message\":{\"content\":\"<think>想\\n一下</think>\\n改好了\\n\"}}]}"; int status = 200, delay = 0;
            Task.Run(() => { while (true) { try { var x = server.GetContext(); url = x.Request.RawUrl; sent = new StreamReader(x.Request.InputStream, Encoding.UTF8).ReadToEnd(); Thread.Sleep(delay); x.Response.StatusCode = status; var b = Encoding.UTF8.GetBytes(reply); x.Response.OutputStream.Write(b, 0, b.Length); x.Response.Close(); } catch (HttpListenerException) { if (!server.IsListening) return; } catch (ObjectDisposedException) { return; } } });
            c.LocalURL = $"http://localhost:{port}/v1/"; c.LocalModel = "m";
            Check(Run(c).Item1 == "改好了" && url == "/v1/chat/completions" && sent.Contains("\"model\":\"m\"") && sent.Contains("原文"), "取出結果並去掉思考內容");
            status = 500; reply = "爆了"; Check(Run(c).Item2 == "AI 處理失敗：HTTP 500：爆了", "伺服器錯誤");
            status = 200; Check(Run(c).Item2.Contains("看不懂回應"), "格式不對");
            delay = 3000; Check(Run(c).Item2 == "等太久沒有回應", "逾時");
            server.Close();
            c.LocalURL = "http://localhost:18766"; c.Timeout = 10; Check(Run(c).Item2 == "連不到 GB10", "連不到，不改用雲端");
        }

        sealed class FakeClipboard : IClipboard
        {
            public string Content; public bool Secret; uint v = 1;
            public uint Version => v;
            public string Read() => Secret ? null : Content;
            public void Write(string s) { Content = s; Secret = false; v++; }
        }

        static void TestRewrite()
        {
            var path = Path.Combine(NewDir(), "ai.json"); var clip = new FakeClipboard();
            var sent = new List<string>(); TaskCompletionSource<string> reply = null; int opened = 0, closed = 0;
            var f = new RewriteFlow(path, clip, (s, c, stop) => { sent.Add(s); reply = new TaskCompletionSource<string>(); return reply.Task; });
            f.Opened += () => opened++; f.Closed += () => closed++;
            void Reply(string s) { reply.SetResult(s); Pump(); }
            f.Begin(); Check(f.IsOpen && f.Old == "" && opened == 1 && !f.CanSubmit, "沒有複製就開空白視窗"); f.Close();
            clip.Write("第一份"); f.Begin(); Check(f.Old == "第一份" && sent.Count == 0, "帶入上框，不自動送出");
            f.Old = "改到一半"; clip.Write("別的"); f.Begin(); Check(f.Old == "改到一半" && opened == 3, "開著時只叫回視窗"); f.Close();
            f.Begin(); Check(f.Old == "別的", "另外複製的下次帶入"); f.Close(); f.Begin(); Check(f.Old == "", "同一份只帶入一次");
            f.Old = "原文"; f.Tone = "正式"; _ = f.Submit(); _ = f.Submit();
            Check(sent.Count == 1 && f.Working && sent[0].Contains("正式") && sent[0].EndsWith("原文"), "帶語氣，不重複送");
            f.Reset(); Check(f.Old == "原文", "處理中不能清空");
            Reply("第一版\n第二行\n"); Check(!f.Working && f.Old == "原文" && f.New == "第一版\n第二行" && f.Polished, "上面舊的，下面新的");
            f.New = "我改過"; _ = f.Submit(); Check(sent[1].EndsWith("我改過"), "再送只送下框"); Reply("第二版"); Check(f.Old == "原文" && f.New == "第二版", "上框不動");
            f.Copy(); Check(clip.Content == "第二版", "複製"); f.Close(); f.Begin(); Check(f.Old == "", "成品不會又帶進來");
            f.Old = "x"; _ = f.Submit(); f.Stop(); Reply("晚到"); Check(f.New == "" && f.Old == "x" && !f.Working, "停止後忽略晚到的結果");
            _ = f.Submit(); reply.SetException(new AIException("連不到")); Pump(); Check(f.Error == "連不到" && f.Old == "x" && f.CanSubmit, "失敗時文字不變，可以重送");
            _ = f.Submit(); Reply("\u001b"); Check(f.Error == "AI 沒有給出結果" && f.New == "", "空的結果");
            f.Use(AISource.codex); Check(AIConfig.Load(path).Source == AISource.codex, "記住來源");
            File.WriteAllText(path, "{壞"); int n = sent.Count; _ = f.Submit(); f.Use(AISource.claude); Check(sent.Count == n && f.Error.Contains("格式錯誤") && File.ReadAllText(path) == "{壞", "壞掉的設定檔不覆蓋");
            f.Close(); Check(f.Old == "" && !f.IsOpen, "關閉後不留內容");
            clip.Write("密碼"); clip.Secret = true; f.Begin(); Check(f.Old == "", "標記為機密的不讀"); f.Close();
            Check(PlainText.Clean("```\n好\r\n\t👨‍👩‍👧\u001b\n```\n") == "好\n\t👨‍👩‍👧" && PlainText.Clean("```\na\n```", false) == "```\na\n```", "清理文字");
        }

        static void TestChat()
        {
            var sent = new List<string>(); TaskCompletionSource<string> reply = null;
            var f = new ChatFlow(Path.Combine(NewDir(), "ai.json"), (s, c, stop) => { sent.Add(s); reply = new TaskCompletionSource<string>(); return reply.Task; });
            f.Begin(); f.Input = " "; _ = f.Submit(); Check(sent.Count == 0 && f.Face == "idle", "空白不送出");
            f.Input = "你好"; _ = f.Submit(); _ = f.Submit(); Check(sent.Count == 1 && f.Face == "typing", "回答中不重複送");
            reply.SetException(new AIException("逾時")); Pump(); Check(f.Error == "逾時" && f.Input == "你好" && f.Face == "idle", "失敗保留打好的字");
            _ = f.Submit(); reply.SetResult("主人好"); Pump(); Check(f.Answer == "主人好" && f.Input == "" && f.Question == "你好" && f.Face == "combo", "回答");
            f.Input = "再問"; _ = f.Submit(); Check(sent.Last() == "再問", "不帶之前的對話");
            f.Close(); reply.SetResult("晚到"); Pump(); Check(f.Answer == "" && f.Question == "", "關閉後清空");
            Check(ChatFlow.Clean("去**一燈**吃麵 ([官網](https://a.b/c))，或[老董](https://x.y)") == "去一燈吃麵，或老董", "去掉連結");
            Check(Prompts.For(AITask.chat, AISource.claude, new DateTime(2027, 1, 1)).Contains("2027年1月1日") && Prompts.For(AITask.chat, AISource.local, DateTime.Now).Contains("你不能上網"), "日期與能不能上網");
        }

        static void TestPipe()
        {
            var got = new List<string>();
            new PipeServer("", true, m => { lock (got) got.Add(m); return m != "bad"; }).Start();
            for (int i = 0; i < 30; i++) if (!PipeServer.Send("coach " + i + " 0")) Check(false, "連線 " + i);
            Parallel.For(0, 8, i => PipeServer.Send("chat"));
            Check(got.Count(m => m.StartsWith("coach")) == 30 && got.Count(m => m == "chat") >= 6, "連續與同時連線");
            int n = got.Count; PipeServer.Send("Chat & calc"); Check(got.Count == n, "不合格式的訊號不處理");
            try { new PipeServer("", true, m => true).Start(); Check(false, "名稱被佔用要發現"); } catch (System.ComponentModel.Win32Exception) { passed++; }
        }

        static void TestCustomCommands()
        {
            var mark = Path.Combine(NewDir(), "ok");
            File.WriteAllText(Paths.Commands, "{\"a\":{\"type\":\"shell\",\"run\":\"'x' > '" + mark.Replace("\\", "\\\\") + "'\"},\"b\":{\"type\":\"怪\"}}");
            Check(!Commands.Run("run zz") && !Commands.Run("run b") && !Commands.Run("a"), "沒有的指令");
            Check(Commands.Run("run a"), "執行"); for (int i = 0; i < 100 && !File.Exists(mark); i++) Thread.Sleep(100);
            Check(File.Exists(mark), "PowerShell 指令有執行");
            string report = null; Commands.Report = t => report = t;
            File.WriteAllText(Paths.Commands, "{壞"); Check(Commands.Run("run a") && report.Contains("執行失敗"), "壞檔要說明，不當成沒有這個指令");
        }

        static void TestShortcut()
        {
            var ctrl = System.Windows.Input.ModifierKeys.Control; var shift = System.Windows.Input.ModifierKeys.Shift;
            Check(Keyboard.Combine(System.Windows.Input.Key.LeftCtrl, ctrl) == 0 && Keyboard.Combine(System.Windows.Input.Key.A, shift) == 0, "只有修飾鍵或會打字的鍵不接受");
            int k = Keyboard.Combine(System.Windows.Input.Key.Space, ctrl | shift);
            Check(k == (0x20 | 256 | 512) && Keyboard.Name(k) == "Ctrl＋Shift＋空白鍵", "組合鍵");
        }

        // MARK: 畫面

        static void Render(string dir)
        {
            Directory.CreateDirectory(dir);
            var s = Settings.Load();
            foreach (var tab in new[] { "輸入", "外觀", "小幫手", "關於" })
            {
                var v = new SettingsView(s); v.Select(tab);
                Shot(UI.Window("喵米設定", 560, 680), v, Path.Combine(dir, "settings-" + Array.IndexOf(new[] { "輸入", "外觀", "小幫手", "關於" }, tab) + ".png"));
            }
            var config = Path.Combine(NewDir(), "ai.json");
            TaskCompletionSource<string> reply = null;
            AskAI ask = (t, c, stop) => { reply = new TaskCompletionSource<string>(); return reply.Task; };
            var r = new RewriteFlow(config, new FakeClipboard { Content = "因為昨天系統有點問題所以報表會晚點給，在麻煩你們等一下，謝謝" }, ask);
            r.Begin(); _ = r.Submit(); reply.SetResult("因為昨天系統出了點問題，報表會晚一點提供，再麻煩各位稍候，謝謝。"); Pump();
            Shot(UI.Window("修飾文句", 740, 660), new RewriteView(r), Path.Combine(dir, "rewrite.png"));
            var h = new ChatFlow(config, ask);
            h.Begin(); Shot(UI.Window("聊天", 520), new ChatView(h), Path.Combine(dir, "chat-ready.png"));
            h.Input = "今天元旦要做什麼好？"; _ = h.Submit(); reply.SetResult("主人新年快樂！元旦就該好好休息，出門曬曬太陽，或窩在家看電影都不錯喵。記得別一直盯著螢幕喔！"); Pump();
            Shot(UI.Window("聊天", 520), new ChatView(h), Path.Combine(dir, "chat.png"));
            Check(Directory.GetFiles(dir, "*.png").Length >= 7, "畫面都畫得出來");
        }

        static void Shot(Window w, FrameworkElement view, string path)
        {
            w.Content = view; w.WindowStartupLocation = WindowStartupLocation.Manual; w.Left = 20; w.Top = 20; w.ShowActivated = false;
            w.Show(); Pump(); w.UpdateLayout();
            var root = (FrameworkElement)VisualTreeHelper.GetChild(w, 0);
            var bmp = new RenderTargetBitmap((int)(root.ActualWidth * 1.5), (int)(root.ActualHeight * 1.5), 144, 144, PixelFormats.Pbgra32);
            bmp.Render(root);
            var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(bmp));
            using (var f = File.Create(path)) png.Save(f);
            w.Close();
        }
    }
}
