using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.AccessControl;
using System.Security.Principal;
using System.Text;
using System.Threading;

namespace MiaoMi
{
    /// <summary>檔案位置。ime 資料夾給輸入法讀（商店 app 也讀得到），其餘只有自己能讀。</summary>
    static class Paths
    {
        /// <summary>測試時改到暫存資料夾</summary>
        public static string Root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), @"AppData\Local\MiaoMi");
        public static string Ime => Path.Combine(Root, "ime");
        public static string Tables => Path.Combine(Ime, "tables");
        public static string Settings => Path.Combine(Ime, "settings.txt");
        public static string AI => Path.Combine(Root, "ai.json");
        public static string Commands => Path.Combine(Root, "commands.json");
        /// <summary>輸入法本體放在版本資料夾，更新時才不會被使用中的檔案擋住</summary>
        public static string Dll => Path.Combine(AppDomain.CurrentDomain.BaseDirectory, typeof(Paths).Assembly.GetName().Version.ToString(3), "MiaoMi.dll");

        /// <summary>建立資料夾，並讓受限制的程式（開始功能表、商店 app）能讀 ime</summary>
        public static void Create()
        {
            Directory.CreateDirectory(Tables);
            var dir = new DirectoryInfo(Ime);
            var acl = dir.GetAccessControl();
            foreach (var sid in new[] { "S-1-15-2-1", "S-1-15-2-2" })
                acl.AddAccessRule(new FileSystemAccessRule(new SecurityIdentifier(sid), FileSystemRights.ReadAndExecute,
                    InheritanceFlags.ContainerInherit | InheritanceFlags.ObjectInherit, PropagationFlags.None, AccessControlType.Allow));
            dir.SetAccessControl(acl);
            if (!File.Exists(Commands))
                File.WriteAllText(Commands, "{\r\n  \"cs\": { \"type\": \"open\", \"app\": \"ms-screenclip:\" }\r\n}\r\n");
        }

        /// <summary>先寫暫存檔再換上去，讀的人不會看到寫到一半的內容</summary>
        public static void WriteAtomic(string path, string text)
        {
            var tmp = path + "." + Guid.NewGuid().ToString("N") + ".tmp";
            File.WriteAllText(tmp, text, new UTF8Encoding(false));
            for (int i = 0; ; i++)
            {
                try
                {
                    if (File.Exists(path)) File.Replace(tmp, path, null); else File.Move(tmp, path);
                    return;
                }
                catch (IOException) when (i < 20) { Thread.Sleep(25); }   // 輸入法正在讀
                catch { File.Delete(tmp); throw; }
            }
        }
    }

    /// <summary>輸入法的設定。改了就存，輸入法在換輸入框時重讀。</summary>
    sealed class Settings : INotifyPropertyChanged
    {
        public event PropertyChangedEventHandler PropertyChanged;

        static readonly Dictionary<string, int> Defaults = new Dictionary<string, int>
        {
            ["coach"] = 1, ["shiftToggle"] = 1, ["activateToast"] = 1, ["mascot"] = 1, ["horizontal"] = 0, ["fixed"] = 0, ["bold"] = 0,
            ["fontSize"] = 16, ["fixedFontSize"] = 18, ["toggleKey"] = 0, ["hints"] = 0, ["adopted"] = 0, ["fixedX"] = -1, ["fixedY"] = -1,
        };
        readonly Dictionary<string, int> values = new Dictionary<string, int>(Defaults);
        string table = "";

        public static Settings Load()
        {
            var s = new Settings();
            if (!File.Exists(Paths.Settings)) return s;
            foreach (var line in File.ReadAllLines(Paths.Settings))
            {
                int eq = line.IndexOf('=');
                if (eq < 0) continue;
                string key = line.Substring(0, eq), value = line.Substring(eq + 1);
                if (key == "table") s.table = value;
                else if (Defaults.ContainsKey(key) && int.TryParse(value, NumberStyles.Integer, CultureInfo.InvariantCulture, out int n)) s.values[key] = n;
            }
            return s;
        }

        void Save() => Paths.WriteAtomic(Paths.Settings, "table=" + table + "\n" + string.Concat(values.Select(p => p.Key + "=" + p.Value.ToString(CultureInfo.InvariantCulture) + "\n")));

        int Get(string key) => values[key];
        void Set(string key, int v, string property)
        {
            if (values[key] == v) return;
            values[key] = v;
            Save();
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(property));
        }
        bool On(string key) => values[key] != 0;
        void Set(string key, bool v, string property) => Set(key, v ? 1 : 0, property);

        public string Table
        {
            get => table;
            set { table = value; Save(); PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Table))); }
        }
        public bool HasTable => table != "" && File.Exists(Path.Combine(Paths.Ime, table));
        public bool Coach { get => On("coach"); set => Set("coach", value, nameof(Coach)); }
        public bool ShiftToggle { get => On("shiftToggle"); set => Set("shiftToggle", value, nameof(ShiftToggle)); }
        public bool ActivateToast { get => On("activateToast"); set => Set("activateToast", value, nameof(ActivateToast)); }
        public bool Mascot { get => On("mascot"); set => Set("mascot", value, nameof(Mascot)); }
        public bool Bold { get => On("bold"); set => Set("bold", value, nameof(Bold)); }
        public bool Horizontal { get => On("horizontal"); set => Set("horizontal", value, nameof(Horizontal)); }
        public bool Fixed
        {
            get => On("fixed");
            // 重新選「螢幕下方」時，拖曳過的位置回到預設
            set { if (value != Fixed) { values["fixedX"] = values["fixedY"] = -1; Set("fixed", value, nameof(Fixed)); } }
        }
        /// <summary>兩種位置各記一個字級，這裡只調目前使用的那一個</summary>
        public int FontSize { get => Get(Fixed ? "fixedFontSize" : "fontSize"); set => Set(Fixed ? "fixedFontSize" : "fontSize", value, nameof(FontSize)); }
        /// <summary>vk 加上修飾鍵：256＝Shift、512＝Ctrl、1024＝Alt、2048＝Win；0＝沒有設定</summary>
        public int ToggleKey { get => Get("toggleKey"); set => Set("toggleKey", value, nameof(ToggleKey)); }
        public int Hints => Get("hints");
        public int Adopted => Get("adopted");

        public void AddCounts(int hints, int adopted)
        {
            values["hints"] += hints;
            Set("adopted", values["adopted"] + adopted, nameof(Adopted));
            if (adopted == 0) { Save(); PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Hints))); }
        }
        public void ResetCounts()
        {
            values["hints"] = values["adopted"] = 0;
            Save();
            PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(nameof(Hints)));
        }
        public void MoveFixed(int x, int y)
        {
            values["fixedX"] = Math.Max(0, Math.Min(1000, x));
            values["fixedY"] = Math.Max(0, Math.Min(1000, y));
            Save();
        }
    }

    sealed class ImportException : Exception { public ImportException(string m) : base(m) { } }

    /// <summary>匯入字表（.cin）與擴充表（.txt）。失敗時原本的字表不變。</summary>
    static class TableImporter
    {
        const string Hint = "可能是檔案格式或文字編碼不符（只支援 UTF-8）。";

        [UnmanagedFunctionPointer(CallingConvention.Winapi, CharSet = CharSet.Unicode)]
        delegate int CompileFn(string src, string dst);
        [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr LoadLibrary(string path);
        [DllImport("kernel32", CharSet = CharSet.Ansi)] static extern IntPtr GetProcAddress(IntPtr module, string name);

        static int Compile(string src, string dst)
        {
            var proc = GetProcAddress(LoadLibrary(Paths.Dll), "MiaoMiCompile");
            if (proc == IntPtr.Zero) throw new ImportException("找不到 MiaoMi.dll，請重新安裝喵米。");
            return Marshal.GetDelegateForFunctionPointer<CompileFn>(proc)(src, dst);
        }

        // 每次用新檔名：舊的可能正被其他程式使用，不能覆蓋
        static string NewName() => "liu-" + DateTime.UtcNow.Ticks.ToString(CultureInfo.InvariantCulture) + ".bin";

        /// <returns>不同字的數量</returns>
        public static int ImportCin(string src, Settings settings)
        {
            var name = NewName();
            int n = Compile(src, Path.Combine(Paths.Ime, name));
            if (n == -1) throw new ImportException("讀不到這個檔案。");
            if (n == -3) throw new ImportException("無法寫入喵米資料夾。");
            if (n <= 0) throw new ImportException("讀不到任何字碼。" + Hint);
            settings.Table = name;
            Clean(name);
            return n;
        }

        public static string ExtensionPath(string src) => Path.Combine(Paths.Tables, Path.GetFileNameWithoutExtension(src) + ".txt");

        public static void ImportExtension(string src, Settings settings)
        {
            var bytes = File.ReadAllBytes(src);
            string text;
            try { text = new UTF8Encoding(false, true).GetString(bytes); } catch (ArgumentException) { text = ""; }
            bool Row(string line)
            {
                var t = line.Trim(' ', '\t');
                int tab = t.IndexOf('\t');
                return !t.StartsWith("#") && tab > 0 && t.Substring(tab).Trim('\t') != "";
            }
            if (!text.TrimStart('\uFEFF').Split('\n', '\r').Any(Row)) throw new ImportException("找不到「編碼<Tab>內容」格式的資料。" + Hint);
            Paths.WriteAtomic(ExtensionPath(src), text);
            // 輸入法看到字表換了檔名才會重讀
            var name = NewName();
            if (settings.HasTable) File.Copy(Path.Combine(Paths.Ime, settings.Table), Path.Combine(Paths.Ime, name));
            settings.Table = name;
            Clean(name);
        }

        /// <summary>刪掉用不到的舊字表；還有程式在用的留到下次</summary>
        static void Clean(string keep)
        {
            foreach (var f in Directory.GetFiles(Paths.Ime, "liu-*.bin").Where(f => Path.GetFileName(f) != keep))
                try { File.Delete(f); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }
}
