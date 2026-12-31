using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Principal;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Input;
using System.Windows.Interop;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace MiaoMi
{
    /// <summary>喵米程式：設定、,,AI、,,SAY 與自訂指令。登入後在背景等輸入法的訊號。</summary>
    sealed class App : Application
    {
        static App current;
        Settings settings;
        Window settingsWindow, rewriteWindow, chatWindow;
        RewriteFlow rewrite;
        ChatFlow chat;
        bool asked;

        [STAThread]
        static int Main(string[] args)
        {
            bool background = args.Contains("--background");
            var first = new Mutex(true, @"Local\MiaoMiApp", out bool mine);
            if (!mine) { if (!background) PipeServer.Send("settings"); return 0; }   // 已經在執行，叫它打開設定
            GC.KeepAlive(first);
            current = new App { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            current.Startup += (s, e) => current.Start(background);
            int code = current.Run();
            GC.KeepAlive(first);
            return code;
        }

        void Start(bool background)
        {
            DispatcherUnhandledException += (s, e) => { MessageBox.Show(e.Exception.Message, "喵米發生錯誤"); e.Handled = true; };
            Paths.Create();
            bool fresh = !File.Exists(Paths.Settings);
            settings = Settings.Load();
            rewrite = new RewriteFlow(Paths.AI, new SystemClipboard(), (t, c, stop) => AIRunner.Run(AITask.rewrite, t, c, stop));
            chat = new ChatFlow(Paths.AI, (t, c, stop) => AIRunner.Run(AITask.chat, t, c, stop));
            new PipeServer("", true, m => (bool)Dispatcher.Invoke(new Func<bool>(() => Handle(m)))).Start();
            new PipeServer("-run", false, m => (bool)Dispatcher.Invoke(new Func<bool>(() => Commands.Run(m)))).Start();
            if (fresh)   // 第一次執行：把喵米加入這個使用者的輸入法，登入時自動啟動
            {
                settings.ResetCounts();
                Keyboard.Install();
                MiaoMi.Startup.Enabled = true;
            }
            if (!background || (fresh && !settings.HasTable)) ShowSettings("輸入");
            // 閒下來時先把視窗準備好：剛開機時第一個視窗要好幾秒，不要讓使用者打了 ,,AI 才等
            Dispatcher.BeginInvoke(new Action(() =>
            {
                EnsureRewrite(); EnsureChat();
                foreach (var w in new[] { rewriteWindow, chatWindow })
                {
                    new WindowInteropHelper(w).EnsureHandle();
                    ((UIElement)w.Content).Measure(new Size(w.Width, 600));
                }
            }), System.Windows.Threading.DispatcherPriority.ApplicationIdle);
        }

        /// <summary>輸入法或畫面上的按鈕送來的訊號。不認得就回傳 false</summary>
        public static bool Handle(string message)
        {
            var app = current;
            if (app == null) return false;
            var parts = message.Split(' ');
            int Number(int i) => i < parts.Length && int.TryParse(parts[i], out int n) ? n : 0;
            switch (parts[0])
            {
                case "rewrite": app.Later(() => { app.EnsureRewrite(); app.rewrite.Begin(); }); return true;
                case "chat": app.Later(() => { app.EnsureChat(); app.chat.Begin(); }); return true;
                case "settings": app.Later(() => app.ShowSettings("輸入")); return true;
                case "help": app.Later(() => app.ShowSettings("關於")); return true;
                case "setup":   // 切到喵米卻沒有字表，每次登入只問一次
                    if (!app.asked && !app.settings.HasTable) { app.asked = true; app.Later(() => app.ShowSettings("輸入")); }
                    return true;
                case "coach": app.settings.AddCounts(Math.Max(0, Math.Min(Number(1), 1000)), Math.Max(0, Math.Min(Number(2), 1000))); return true;
                case "fixed": app.settings.MoveFixed(Number(1), Number(2)); return true;
                default: return false;
            }
        }

        /// <summary>先回覆輸入法，再開視窗</summary>
        void Later(Action action) => Dispatcher.BeginInvoke(action);

        void ShowSettings(string tab)
        {
            if (settingsWindow == null)
            {
                settingsWindow = UI.Window("喵米設定", 560, 680);
                settingsWindow.MinWidth = 520; settingsWindow.MinHeight = 420;
                settingsWindow.Content = new SettingsView(settings);
                settingsWindow.Closed += (s, e) => settingsWindow = null;
            }
            ((SettingsView)settingsWindow.Content).Select(tab);
            Front(settingsWindow);
        }

        void EnsureRewrite()
        {
            if (rewriteWindow != null) return;
            rewriteWindow = UI.Window("喵米：修飾文句", 740, 660);
            rewriteWindow.MinWidth = 620; rewriteWindow.MinHeight = 420;
            var view = new RewriteView(rewrite);
            rewriteWindow.Content = view;
            Attach(rewriteWindow, rewrite, view.FocusBox);
        }

        void EnsureChat()
        {
            if (chatWindow != null) return;
            chatWindow = UI.Window("喵米：聊天", 520);
            chatWindow.ResizeMode = ResizeMode.CanMinimize;
            var view = new ChatView(chat);
            chatWindow.Content = view;
            Attach(chatWindow, chat, view.FocusBox);
        }

        /// <summary>關閉視窗只是隱藏並清掉內容</summary>
        static void Attach(Window w, Flow flow, Action focus)
        {
            flow.Opened += () => { Front(w); focus(); };
            flow.Closed += w.Hide;
            w.Closing += (s, e) => { e.Cancel = true; flow.Close(); };
        }

        [DllImport("user32")] static extern bool SetForegroundWindow(IntPtr h);

        static void Front(Window w)
        {
            w.Show();
            if (w.WindowState == WindowState.Minimized) w.WindowState = WindowState.Normal;
            w.Activate();
            SetForegroundWindow(new WindowInteropHelper(w).Handle);
        }
    }

    /// <summary>登入時自動啟動</summary>
    static class Startup
    {
        const string Key = @"Software\Microsoft\Windows\CurrentVersion\Run";
        public static bool Enabled
        {
            get { using (var k = Registry.CurrentUser.OpenSubKey(Key)) return k?.GetValue("MiaoMi") != null; }
            set
            {
                using (var k = Registry.CurrentUser.CreateSubKey(Key))
                    if (value) k.SetValue("MiaoMi", "\"" + Process.GetCurrentProcess().MainModule.FileName + "\" --background"); else k.DeleteValue("MiaoMi", false);
            }
        }
    }

    static class Keyboard
    {
        const string Profile = "0x0404:{5B0C2E0B-8C63-4F0E-9B1D-6A1F3C9E7A21}{A3D7F6C4-2B1E-4E55-8D0A-91C4E27B5F36}";
        [DllImport("input.dll", CharSet = CharSet.Unicode)] static extern bool InstallLayoutOrTip(string profile, uint flags);

        /// <summary>加入目前使用者的輸入法清單</summary>
        public static bool Install()
        {
            try { return InstallLayoutOrTip(Profile, 0); }
            catch (Exception e) when (e is DllNotFoundException || e is EntryPointNotFoundException) { return false; }
        }

        /// <summary>設定檔裡的切換鍵。沒有搭配 Ctrl／Alt／Win（功能鍵除外）回傳 0，避免打字時誤觸</summary>
        public static int Combine(Key key, ModifierKeys mods)
        {
            if (new[] { Key.LeftShift, Key.RightShift, Key.LeftCtrl, Key.RightCtrl, Key.LeftAlt, Key.RightAlt, Key.LWin, Key.RWin, Key.None, Key.CapsLock }.Contains(key)) return 0;
            bool function = key >= Key.F1 && key <= Key.F24;
            if (!function && (mods & (ModifierKeys.Control | ModifierKeys.Alt)) == 0) return 0;
            return (KeyInterop.VirtualKeyFromKey(key) & 255) | ((mods & ModifierKeys.Shift) != 0 ? 256 : 0) | ((mods & ModifierKeys.Control) != 0 ? 512 : 0) |
                   ((mods & ModifierKeys.Alt) != 0 ? 1024 : 0) | ((mods & ModifierKeys.Windows) != 0 ? 2048 : 0);
        }

        public static string Name(int combo)
        {
            var parts = new List<string>();
            if ((combo & 512) != 0) parts.Add("Ctrl");
            if ((combo & 1024) != 0) parts.Add("Alt");
            if ((combo & 256) != 0) parts.Add("Shift");
            if ((combo & 2048) != 0) parts.Add("Win");
            var key = KeyInterop.KeyFromVirtualKey(combo & 255);
            parts.Add(key == Key.Space ? "空白鍵" : key >= Key.D0 && key <= Key.D9 ? ((char)('0' + key - Key.D0)).ToString() : key.ToString());
            return string.Join("＋", parts);
        }
    }

    sealed class SystemClipboard : IClipboard
    {
        [DllImport("user32")] static extern uint GetClipboardSequenceNumber();
        /// <summary>密碼管理工具用這些格式表示不要讀取</summary>
        static readonly string[] Secret = { "ExcludeClipboardContentFromMonitorProcessing", "Clipboard Viewer Ignore" };

        public uint Version => GetClipboardSequenceNumber();
        public string Read()
        {
            try { return Secret.Any(Clipboard.ContainsData) || !Clipboard.ContainsText() ? null : Clipboard.GetText(); }
            catch (ExternalException) { return null; }   // 別的程式正在使用剪貼簿
        }
        public void Write(string text)
        {
            for (int i = 0; ; i++)
                try { Clipboard.SetDataObject(text, true); return; }
                catch (ExternalException) when (i < 5) { Thread.Sleep(30); }
        }
    }

    /// <summary>自訂的 ,, 指令（commands.json）。type：open 打開程式或網址；shell 執行 PowerShell</summary>
    static class Commands
    {
        public static Action<string> Report = text => Application.Current?.Dispatcher.BeginInvoke(new Action(() => MessageBox.Show(text, "喵米")));

        public static bool Run(string message)
        {
            if (!message.StartsWith("run ")) return false;
            try
            {
                if (!(new JavaScriptSerializer().DeserializeObject(File.ReadAllText(Paths.Commands)) is Dictionary<string, object> all) ||
                    !all.TryGetValue(message.Substring(4), out var found) || !(found is Dictionary<string, object> c)) return false;
                string Value(string key) => c.TryGetValue(key, out var v) ? v as string ?? "" : "";
                if (Value("type") == "open") Process.Start(new ProcessStartInfo(Environment.ExpandEnvironmentVariables(Value("app"))) { UseShellExecute = true });
                else if (Value("type") == "shell")
                    Process.Start(new ProcessStartInfo("powershell.exe", "-NoProfile -EncodedCommand " + Convert.ToBase64String(Encoding.Unicode.GetBytes(Value("run")))) { UseShellExecute = false, CreateNoWindow = true });
                else return false;
                return true;
            }
            catch (Exception e) when (e is IOException || e is ArgumentException || e is InvalidOperationException || e is Win32Exception)
            {
                Report("自訂指令執行失敗：" + e.Message + "\n設定檔：" + Paths.Commands);
                return true;
            }
        }
    }

    /// <summary>接收輸入法的訊號。只有同一個使用者能連；shared＝商店 app 等受限制的程式也能連</summary>
    sealed class PipeServer
    {
        [StructLayout(LayoutKind.Sequential)] struct SecurityAttributes { public int Length; public IntPtr Descriptor; public int Inherit; }
        [DllImport("advapi32", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string sddl, int revision, out IntPtr descriptor, IntPtr size);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern SafePipeHandle CreateNamedPipe(string name, uint open, uint mode, uint instances, uint outSize, uint inSize, uint timeout, ref SecurityAttributes security);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool CallNamedPipe(string name, byte[] input, int inSize, byte[] output, int outSize, out int read, uint timeout);

        static string Sid => WindowsIdentity.GetCurrent().User.Value;
        static string Name(string suffix) => @"\\.\pipe\MiaoMi-" + Sid + suffix;

        readonly string name, sddl;
        readonly Func<string, bool> handle;

        public PipeServer(string suffix, bool shared, Func<string, bool> handle)
        {
            name = Name(suffix);
            this.handle = handle;
            sddl = shared ? $"D:P(A;;FA;;;{Sid})(A;;GRGW;;;AC)S:(ML;;NW;;;LW)" : $"D:P(A;;FA;;;{Sid})";
        }

        public static bool Send(string message)
        {
            var data = Encoding.UTF8.GetBytes(message);
            return CallNamedPipe(Name(""), data, data.Length, new byte[8], 8, out _, 2000);
        }

        NamedPipeServerStream Create(bool first)
        {
            if (!ConvertStringSecurityDescriptorToSecurityDescriptor(sddl, 1, out var descriptor, IntPtr.Zero)) throw new Win32Exception();
            var security = new SecurityAttributes { Length = Marshal.SizeOf<SecurityAttributes>(), Descriptor = descriptor };
            // 雙向、非同步、訊息模式、拒絕遠端；第一個必須是我們自己建立的
            var h = CreateNamedPipe(name, 0x40000003u | (first ? 0x00080000u : 0), 0x4 | 0x2 | 0x8, 4, 256, 256, 0, ref security);
            Marshal.FreeHGlobal(descriptor);
            if (h.IsInvalid) throw new Win32Exception();
            return new NamedPipeServerStream(PipeDirection.InOut, true, false, h);
        }

        public void Start()
        {
            var next = Create(true);
            Task.Run(async () =>
            {
                while (true)
                {
                    var pipe = next;
                    try { await pipe.WaitForConnectionAsync(); } catch (IOException) { }
                    next = Create(false);   // 先準備好下一個，連線才不會落空
                    _ = Serve(pipe);
                }
            });
        }

        async Task Serve(NamedPipeServerStream pipe)
        {
            using (pipe)
                try
                {
                    var buffer = new byte[256];
                    var read = pipe.ReadAsync(buffer, 0, buffer.Length);
                    if (await Task.WhenAny(read, Task.Delay(1000)) != read) return;
                    var message = Encoding.UTF8.GetString(buffer, 0, read.Result);
                    bool ok = Regex.IsMatch(message, @"^[a-z]+( [\w,.*;'\[\]/=\\`-]+)*$") && handle(message);
                    var reply = Encoding.ASCII.GetBytes(ok ? "ok" : "no");
                    await pipe.WriteAsync(reply, 0, reply.Length);
                    pipe.WaitForPipeDrain();
                }
                catch (Exception e) when (e is IOException || e is AggregateException || e is ObjectDisposedException || e is InvalidOperationException || e is TaskCanceledException) { }
        }
    }
}
