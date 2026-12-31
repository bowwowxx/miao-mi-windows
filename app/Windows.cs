using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Media;

namespace MiaoMi
{
    /// <summary>喵米設定：輸入、外觀、小幫手、關於</summary>
    sealed class SettingsView : DockPanel
    {
        readonly Settings settings;
        readonly Dictionary<string, (RadioButton, FrameworkElement)> tabs = new Dictionary<string, (RadioButton, FrameworkElement)>();
        readonly ScrollViewer page = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Padding = new Thickness(24, 16, 24, 8), Focusable = false };

        public SettingsView(Settings settings)
        {
            this.settings = settings;
            var bar = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, 14, 0, 0) };
            SetDock(bar, Dock.Top);
            Children.Add(bar);
            Children.Add(page);
            foreach (var (name, view) in new[] { ("輸入", Input()), ("外觀", Appearance()), ("小幫手", Helper()), ("關於", About()) })
            {
                var b = new RadioButton { Content = name, Style = (Style)UI.Theme["Segment"], GroupName = "tabs", FontSize = 15 };
                b.Checked += (s, e) => { page.Content = view; page.ScrollToTop(); };
                tabs[name] = (b, view);
                bar.Children.Add(b);
            }
            Select("輸入");
        }

        public void Select(string tab) => tabs[tab].Item1.IsChecked = true;

        void OnChange(Action update)
        {
            settings.PropertyChanged += (s, e) => update();
            update();
        }

        // MARK: 輸入

        FrameworkElement Input()
        {
            var table = UI.Text("");
            var import = UI.Button("匯入⋯", Import, "Primary");
            OnChange(() => table.Text = settings.HasTable ? "嘸蝦米字表：已匯入" : "嘸蝦米字表：還沒有字表");

            var add = UI.Button("加入⋯", () => Report(Keyboard.Install() ? "已把喵米加入輸入法。按 Win＋空白鍵就能切換。" : "加不進去。請到 Windows 設定 → 時間與語言 → 語言與地區 → 中文（台灣）→ 鍵盤，自己新增「喵米」。"));

            var count = UI.Text("");
            var reset = UI.Button("歸零", settings.ResetCounts);
            var counts = UI.Row(count, reset);
            OnChange(() =>
            {
                count.Text = $"教過 {settings.Hints} 次，學會 {settings.Adopted} 次";
                reset.IsEnabled = settings.Hints + settings.Adopted > 0;
                counts.Visibility = settings.Coach ? Visibility.Visible : Visibility.Collapsed;
            });
            return UI.Stack(
                UI.Card(null, "選擇 liu.cin，也可以選擴充表（.txt）。只在這台電腦使用，不會上傳。", UI.Row(table, import), UI.Row("加入 Windows 輸入法清單", add)),
                UI.Card("中文／英文切換", "也可以按 Ctrl＋空白鍵，或點工作列的「中」。",
                    UI.Row("單按 Shift 切換", UI.Switch(settings, nameof(Settings.ShiftToggle), "單按 Shift 切換")),
                    UI.Row("另外指定按鍵", Shortcut())),
                UI.Card(null, "同一個字有更短的打法時，貓娘會教你。", UI.Row("拆碼教練", UI.Switch(settings, nameof(Settings.Coach), "拆碼教練")), counts));
        }

        void Import()
        {
            var pick = new Microsoft.Win32.OpenFileDialog { Title = "選擇嘸蝦米字表（.cin）或擴充表（.txt）", Filter = "字表與擴充表|*.cin;*.txt|所有檔案|*.*" };
            if (pick.ShowDialog(Window.GetWindow(this)) != true) return;
            try
            {
                if (Path.GetExtension(pick.FileName).Equals(".txt", StringComparison.OrdinalIgnoreCase))
                {
                    if (File.Exists(TableImporter.ExtensionPath(pick.FileName)) &&
                        MessageBox.Show(Window.GetWindow(this), $"要以「{Path.GetFileName(pick.FileName)}」覆蓋原本的擴充表嗎？", "已有同名的擴充表", MessageBoxButton.OKCancel) != MessageBoxResult.OK) return;
                    TableImporter.ImportExtension(pick.FileName, settings);
                    Report("擴充表匯入成功。");
                }
                else Report($"字表匯入成功，共 {TableImporter.ImportCin(pick.FileName, settings)} 字。\n切換到喵米就能打字：空白鍵送字，Shift 切英文，,,H 看說明。");
            }
            catch (Exception e) when (e is ImportException || e is IOException || e is UnauthorizedAccessException)
            {
                MessageBox.Show(Window.GetWindow(this), e.Message + "\n原本的字表沒有變動。", "匯入失敗", MessageBoxButton.OK, MessageBoxImage.Warning);
            }
        }

        void Report(string text) => MessageBox.Show(Window.GetWindow(this), text, "喵米");

        /// <summary>按下按鈕後，記錄下一個組合鍵</summary>
        FrameworkElement Shortcut()
        {
            bool recording = false;
            Button record = null, clear = null;
            void Show()
            {
                record.Content = recording ? "請按組合鍵⋯（Esc 取消）" : settings.ToggleKey == 0 ? "設定⋯" : Keyboard.Name(settings.ToggleKey);
                clear.Visibility = settings.ToggleKey != 0 && !recording ? Visibility.Visible : Visibility.Collapsed;
            }
            record = UI.Button("", () => { recording = true; Show(); });
            clear = UI.Button("清除", () => settings.ToggleKey = 0, "Plain");
            record.PreviewKeyDown += (s, e) =>
            {
                if (!recording) return;
                e.Handled = true;
                var key = e.Key == Key.System ? e.SystemKey : e.Key == Key.ImeProcessed ? e.ImeProcessedKey : e.Key;
                if (key == Key.Escape) { recording = false; Show(); return; }
                int combo = Keyboard.Combine(key, System.Windows.Input.Keyboard.Modifiers);
                if (combo == 0) return;   // 還只按著修飾鍵，或沒有搭配 Ctrl／Alt
                recording = false;
                settings.ToggleKey = combo;
                Show();
            };
            record.LostKeyboardFocus += (s, e) => { recording = false; Show(); };
            OnChange(Show);
            return UI.Across(4, clear, record);
        }

        // MARK: 外觀

        FrameworkElement Appearance()
        {
            var (place, showPlace) = UI.Segments("選字窗位置", new[] { (false, "跟著游標"), (true, "螢幕下方") }, v => settings.Fixed = v);
            var (flow, showFlow) = UI.Segments("排列", new[] { (false, "直排"), (true, "橫排") }, v => settings.Horizontal = v);
            var flowRow = UI.Row("排列", flow);
            var number = UI.Text("");
            number.Width = 24; number.TextAlignment = TextAlignment.Right;
            var slider = new Slider { Minimum = 10, Width = 180, VerticalAlignment = VerticalAlignment.Center, IsSnapToTickEnabled = true, TickFrequency = 1 };
            AutomationProperties.SetName(slider, "字體大小");
            bool updating = false;
            slider.ValueChanged += (s, e) => { if (!updating) settings.FontSize = (int)e.NewValue; };

            var preview = new Border { Background = UI.Brush("Card"), BorderBrush = UI.Brush("Line"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(7), Padding = new Thickness(5), HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
            var cat = UI.Picture("typing", 56);
            cat.VerticalAlignment = VerticalAlignment.Top;
            var stage = new Border { Background = UI.Brush("Soft"), CornerRadius = new CornerRadius(9), Padding = new Thickness(16), MinHeight = 150, Margin = new Thickness(0, 0, 0, 16), Child = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, Children = { preview, cat } } };
            OnChange(() =>
            {
                showPlace(settings.Fixed); showFlow(settings.Horizontal);
                flowRow.Visibility = settings.Fixed ? Visibility.Collapsed : Visibility.Visible;
                updating = true;
                slider.Maximum = settings.Fixed ? 48 : 30;
                slider.Value = settings.FontSize;
                updating = false;
                number.Text = settings.FontSize.ToString();
                cat.Visibility = settings.Mascot ? Visibility.Visible : Visibility.Collapsed;
                var list = new StackPanel { Orientation = settings.Fixed || settings.Horizontal ? Orientation.Horizontal : Orientation.Vertical };
                foreach (var (s, i) in new[] { "１喵", "２米", "３貓" }.Select((s, i) => (s, i)))
                {
                    var t = UI.Text(s, settings.FontSize, settings.Bold);
                    if (i == 0) t.Foreground = SystemColors.HighlightTextBrush;
                    list.Children.Add(new Border { Child = t, Padding = new Thickness(7, 2, 7, 2), CornerRadius = new CornerRadius(4), Background = i == 0 ? SystemColors.HighlightBrush : Brushes.Transparent });
                }
                preview.Child = list;
            });
            return UI.Stack(stage,
                UI.Card("選字窗", null, UI.Row("位置", place), flowRow, UI.Row("字體大小", UI.Across(8, slider, number)), UI.Row("字體加粗", UI.Switch(settings, nameof(Settings.Bold), "字體加粗"))),
                UI.Card(null, "放在螢幕下方時，可以用滑鼠拖到喜歡的位置。", UI.Row("顯示貓娘", UI.Switch(settings, nameof(Settings.Mascot), "顯示貓娘")), UI.Row("切換到喵米時顯示目前模式", UI.Switch(settings, nameof(Settings.ActivateToast), "切換到喵米時顯示目前模式"))));
        }

        // MARK: 小幫手

        FrameworkElement Helper()
        {
            var body = new StackPanel();
            void Build()
            {
                body.Children.Clear();
                AIConfig c;
                try { c = AIConfig.Load(Paths.AI); }
                catch
                {
                    body.Children.Add(UI.Card("AI 來源", null, UI.Row(UI.Text("ai.json 格式錯誤，請先修正。", 14, false, "Bad"), UI.Button("打開檔案", () => Open(Paths.AI)))));
                    return;
                }
                void Save() { try { c.Save(Paths.AI); } catch (IOException e) { Report(e.Message); } }
                TextBox Field(string value, string hint, Action<string> set, string name)
                {
                    var t = new TextBox { Text = value, Tag = hint, Width = 260 };
                    AutomationProperties.SetName(t, name);
                    t.TextChanged += (s, e) => { set(t.Text.Trim()); Save(); };
                    return t;
                }
                var (source, show) = UI.Segments("使用", UI.Sources(c), s => { c.Source = s; Save(); Build(); });
                show(c.Source);
                var rows = new List<FrameworkElement> { UI.Row("使用", source) };
                string note;
                if (c.Source == AISource.local)
                {
                    rows.Add(UI.Row("位址", Field(c.LocalURL, "http://主機:8888/v1", v => c.LocalURL = v, "位址")));
                    rows.Add(UI.Row("模型", Field(c.LocalModel, "模型名稱", v => c.LocalModel = v, "模型")));
                    note = "文字只送到這個位址。連不到時只會提示，不會改送雲端。";
                }
                else
                {
                    bool claude = c.Source == AISource.claude;
                    var name = claude ? "claude" : "codex";
                    var follow = claude ? CliSettings.ClaudeModel : CliSettings.CodexModel;
                    rows.Add(UI.Row("模型", Field(claude ? c.ClaudeModel : c.CodexModel, follow == "" ? "預設" : follow, v => { if (claude) c.ClaudeModel = v; else c.CodexModel = v; }, "模型")));
                    var found = AIRunner.FindCommand(name, claude ? c.ClaudePath : c.CodexPath);
                    rows.Add(UI.Row(name + " 指令", UI.Text(found == null ? "找不到，請先安裝" : "已安裝", 14, false, found == null ? "Bad" : "Dim")));
                    note = $"文字會送到 {(claude ? "Anthropic" : "OpenAI")}。需要先安裝並登入 {name} 指令；模型留空就跟著 {(claude ? "Claude Code" : "Codex")} 的設定。";
                }
                body.Children.Add(UI.Card("AI 來源", note, rows.ToArray()));
            }
            body.IsVisibleChanged += (s, e) => { if (body.IsVisible) Build(); };
            Build();
            var login = new CheckBox { Style = (Style)UI.Theme["Switch"], IsChecked = Startup.Enabled };
            AutomationProperties.SetName(login, "登入時自動啟動");
            login.Click += (s, e) => Startup.Enabled = login.IsChecked == true;
            return UI.Stack(
                UI.Card(null, null, UI.Row(",,AI", UI.Button("修飾文句", () => App.Handle("rewrite"))), UI.Row(",,SAY", UI.Button("跟貓娘聊天", () => App.Handle("chat")))),
                body,
                UI.Card(null, "喵米要在背景執行，上面的指令、拆碼教練的統計與自訂指令才有作用。", UI.Row("登入時自動啟動", login), UI.Row("結束喵米（不影響打字）", UI.Button("結束", () => Application.Current?.Shutdown()))));
        }

        // MARK: 關於

        FrameworkElement About()
        {
            FrameworkElement Line(string key, string text) { var t = UI.Text(text, 14, false, "Dim"); return UI.Row(key, t); }
            var version = Assembly.GetExecutingAssembly().GetName().Version;
            var head = UI.Stack(UI.Picture("idle", 110), UI.Text("喵米", 22, true), UI.Text("版本 " + version.ToString(3), 13, false, "Dim"));
            foreach (var t in head.Children.OfType<TextBlock>()) t.HorizontalAlignment = HorizontalAlignment.Center;
            head.Margin = new Thickness(0, 0, 0, 16);
            return UI.Stack(head,
                UI.Card("打字", null, Line("空白鍵", "送字"), Line("數字鍵", "選字"), Line("V／R／S／F", "選第 2～5 個字"), Line("Shift", "切換中文／英文"), Line("Shift＋8", "沒有候選字時，用 * 代替不確定的碼")),
                UI.Card("指令", "指令打完按空白鍵。",
                    Line(",,AI", "修飾文句，先複製文字會自動帶入"), Line(",,SAY", "跟貓娘聊天"), Line(",,ZH", "用注音查嘸蝦米碼，Esc 離開"), Line(",,TO", "找同音字，Esc 離開"),
                    Line(",,T　,,S", "繁體、簡體"), Line(",,TS　,,ST", "繁→簡、簡→繁"), Line(",,V", "貼上純文字"), Line(",,VT　,,VS", "貼上並轉成繁體、簡體"),
                    Line(",,C", "顯示目前模式"), Line(",,RL", "重載字表"), Line(",,H", "顯示這份說明"), Line(",,CS", "螢幕截圖（自訂指令的例子）")),
                UI.Card("檔案", "commands.json 可以自訂 ,, 指令；擴充表放在 ime\\tables。", UI.Row("喵米資料夾", UI.Button("打開", () => Open(Paths.Root)))),
                UI.Card("授權", null, Line("OhMyBias（原始程式）", "MIT"), Line("威注音（注音對照）", "MIT"), Line("OpenCC（繁簡對照）", "Apache 2.0"), Line("萌典（字頻）", "CC0")));
        }

        static void Open(string path) { try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); } catch (Win32Exception) { } }
    }

    /// <summary>修飾文句：上面是舊的，下面是 AI 修好的</summary>
    sealed class RewriteView : DockPanel
    {
        readonly TextBox old, polished;

        public RewriteView(RewriteFlow flow)
        {
            Margin = new Thickness(18, 14, 18, 16);
            var (tone, showTone) = UI.Segments("語氣", RewriteFlow.Tones.Select(t => (t, t)), t => flow.Tone = t);
            var (source, showSource) = UI.Segments("來源", UI.Sources(flow.Config), flow.Use);
            var top = UI.Row(UI.Text("修飾文句", 17, true), UI.Across(10, tone, source));
            SetDock(top, Dock.Top);

            TextBox Box(string property, string hint)
            {
                var t = new TextBox { AcceptsReturn = true, TextWrapping = TextWrapping.Wrap, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, FontSize = 15, Tag = hint, VerticalContentAlignment = VerticalAlignment.Top };
                t.SetBinding(TextBox.TextProperty, new Binding(property) { Source = flow, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged, Mode = BindingMode.TwoWay });
                return t;
            }
            old = Box(nameof(RewriteFlow.Old), "輸入或貼上要修飾的文字");
            polished = Box(nameof(RewriteFlow.New), "修好的文字會出現在這裡");
            AutomationProperties.SetName(old, "舊的文字");
            AutomationProperties.SetName(polished, "AI 修好的文字");
            TextBlock oldTitle = UI.Text("", 13, false, "Dim"), newTitle = UI.Text("", 13, false, "Dim");
            Button copy = null;
            copy = UI.Button("複製", async () => { flow.Copy(); copy.Content = "✓ 已複製"; await Task.Delay(1500); copy.Content = "複製"; });

            var status = UI.Text("", 13, false, "Dim");
            var clear = UI.Button("清空", flow.Reset);
            var stop = UI.Button("停止", flow.Stop);
            var send = UI.Button("送出 Ctrl＋Enter", async () => await flow.Submit(), "Primary");
            var bottom = UI.Row(status, UI.Across(8, clear, stop, send));
            SetDock(bottom, Dock.Bottom);

            var grid = new Grid();
            foreach (var h in new[] { GridLength.Auto, new GridLength(1, GridUnitType.Star), GridLength.Auto, new GridLength(1, GridUnitType.Star) }) grid.RowDefinitions.Add(new RowDefinition { Height = h });
            int row = 0;
            foreach (var e in new[] { UI.Row(oldTitle, null), old, UI.Row(newTitle, copy), polished }) { Grid.SetRow(e, row++); grid.Children.Add(e); }
            ((FrameworkElement)grid.Children[0]).MinHeight = 28;
            Children.Add(top); Children.Add(bottom); Children.Add(grid);

            bool wasPolished = false, wasOpen = false;
            void Update()
            {
                string Title(string name, string text) => text == "" ? name : $"{name}・{text.Replace("\r", "").Length} 字";
                oldTitle.Text = Title("舊的", flow.Old);
                newTitle.Text = Title("AI 修好的", flow.New);
                old.IsReadOnly = flow.Polished || flow.Working;
                polished.IsReadOnly = !flow.Polished || flow.Working;
                copy.Visibility = flow.New == "" ? Visibility.Hidden : Visibility.Visible;
                tone.IsEnabled = source.IsEnabled = !flow.Working;
                showTone(flow.Tone); showSource(flow.Config.Source);
                clear.IsEnabled = !flow.Working && (flow.Old != "" || flow.New != "");
                stop.Visibility = flow.Working ? Visibility.Visible : Visibility.Collapsed;
                send.Visibility = flow.Working ? Visibility.Collapsed : Visibility.Visible;
                send.IsEnabled = flow.CanSubmit;
                status.Text = flow.Working ? flow.Config.Name(flow.Config.Source) + " 修飾中⋯" : flow.Error ?? (flow.Polished ? "下面的文字可以再改、再送出" : "");
                status.Foreground = UI.Brush(flow.Error != null && !flow.Working ? "Bad" : "Dim");
                if (flow.Polished != wasPolished || flow.IsOpen != wasOpen) { wasPolished = flow.Polished; wasOpen = flow.IsOpen; Dispatcher.BeginInvoke((Action)FocusBox); }
            }
            flow.PropertyChanged += (s, e) => Update();
            Update();
            PreviewKeyDown += async (s, e) =>
            {
                if (e.Key == Key.Enter && System.Windows.Input.Keyboard.Modifiers == ModifierKeys.Control) { e.Handled = true; await flow.Submit(); }
            };
        }

        public void FocusBox()
        {
            var t = polished.IsReadOnly ? old : polished;
            t.Focus();
            t.CaretIndex = t.Text.Length;
        }
    }

    /// <summary>跟貓娘聊天</summary>
    sealed class ChatView : StackPanel
    {
        readonly TextBox input;

        public ChatView(ChatFlow flow)
        {
            Margin = new Thickness(18, 12, 18, 16);
            var (source, showSource) = UI.Segments("來源", UI.Sources(flow.Config), flow.Use);
            Children.Add(UI.Row(UI.Text("跟貓娘聊天", 17, true), source));

            var cat = UI.Picture("idle", 104);
            var question = UI.Text("", 12.5, false, "Dim");
            question.MaxHeight = 36; question.TextTrimming = TextTrimming.CharacterEllipsis;
            var answer = new TextBox { IsReadOnly = true, TextWrapping = TextWrapping.Wrap, BorderThickness = new Thickness(0), Background = Brushes.Transparent, FontSize = 15, IsTabStop = false, Style = null, Foreground = UI.Brush("Ink"), MaxHeight = 320, VerticalScrollBarVisibility = ScrollBarVisibility.Auto };
            AutomationProperties.SetName(answer, "貓娘的回答");
            var bubble = new Border { Child = answer, Background = UI.Brush("Card"), BorderBrush = UI.Brush("Line"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(12), Padding = new Thickness(10, 7, 10, 7), HorizontalAlignment = HorizontalAlignment.Left };
            // 尾巴指向貓娘，蓋住泡泡的邊線
            var tail = new System.Windows.Shapes.Path { Data = Geometry.Parse("M 9,0 L 0,7 L 9,14"), Fill = UI.Brush("Card"), Stroke = UI.Brush("Line"), StrokeThickness = 1, HorizontalAlignment = HorizontalAlignment.Left, VerticalAlignment = VerticalAlignment.Center, Margin = new Thickness(-8, 0, 0, 0) };
            var say = UI.Stack(question, new Grid { Margin = new Thickness(8, 4, 0, 0), Children = { bubble, tail } });
            say.VerticalAlignment = VerticalAlignment.Center;
            var talk = new DockPanel { Margin = new Thickness(0, 6, 0, 10), MinHeight = 110 };
            SetZIndex(tail, 1);
            DockPanel.SetDock(cat, Dock.Left);
            talk.Children.Add(cat); talk.Children.Add(say);
            Children.Add(talk);

            input = new TextBox { Tag = "想聊什麼？", FontSize = 15 };
            AutomationProperties.SetName(input, "想聊什麼？");
            input.SetBinding(TextBox.TextProperty, new Binding(nameof(ChatFlow.Input)) { Source = flow, UpdateSourceTrigger = UpdateSourceTrigger.PropertyChanged });
            input.KeyDown += async (s, e) => { if (e.Key == Key.Enter) { e.Handled = true; await flow.Submit(); } };
            Children.Add(input);
            var note = UI.Text("", 12.5, false, "Dim");
            note.Margin = new Thickness(2, 8, 0, 0);
            Children.Add(note);
            PreviewKeyDown += (s, e) => { if (e.Key == Key.Escape) { e.Handled = true; flow.Close(); } };

            int round = 0;
            bool wasWorking = false;
            async void Wait()   // 等超過 5 秒，多半是在上網查
            {
                int mine = ++round;
                await Task.Delay(5000);
                if (mine == round && flow.Working && flow.CanSearch) answer.Text = "我查一下喔⋯⋯";
            }
            void Update()
            {
                cat.Source = UI.Mascot(flow.Face);
                question.Text = flow.Question;
                question.Visibility = flow.Question == "" ? Visibility.Collapsed : Visibility.Visible;
                if (flow.Working && !wasWorking) { answer.Text = "嗯⋯⋯"; Wait(); }
                else if (!flow.Working) { round++; answer.Text = flow.Error ?? (flow.Answer == "" ? "主人，找我嗎？" : flow.Answer); }
                answer.Foreground = UI.Brush(flow.Error != null && !flow.Working ? "Bad" : "Ink");
                source.IsEnabled = !flow.Working;
                input.IsReadOnly = flow.Working;
                showSource(flow.Config.Source);
                note.Text = "按 Enter 送出，Esc 關閉。她不記得上一句，也看不到你的檔案和螢幕。" + (flow.CanSearch ? "會變動的事會上網查。" : flow.Config.Name(flow.Config.Source) + " 不能上網查。");
                wasWorking = flow.Working;
            }
            flow.PropertyChanged += (s, e) => Update();
            Update();
        }

        public void FocusBox() => input.Focus();
    }
}
