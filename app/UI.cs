using System;
using System.Collections.Generic;
using System.Linq;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace MiaoMi
{
    /// <summary>組畫面的小工具，顏色與樣式在 Theme.xaml</summary>
    static class UI
    {
        static ResourceDictionary theme;
        public static ResourceDictionary Theme => theme ?? (theme = new ResourceDictionary { Source = new Uri("pack://application:,,,/MiaoMi;component/Theme.xaml") });
        public static Brush Brush(string name) => (Brush)Theme[name];

        public static Window Window(string title, double width, double height = double.NaN)
        {
            var w = new Window
            {
                Title = title, Width = width, Background = Brush("Back"), Foreground = Brush("Ink"), FontFamily = new FontFamily("Microsoft JhengHei UI, Segoe UI"), FontSize = 14,
                UseLayoutRounding = true, WindowStartupLocation = WindowStartupLocation.CenterScreen, Icon = BitmapFrame.Create(new Uri("pack://application:,,,/MiaoMi;component/assets/miaomi.ico")),
            };
            TextOptions.SetTextFormattingMode(w, TextFormattingMode.Display);
            if (double.IsNaN(height)) w.SizeToContent = SizeToContent.Height; else w.Height = height;
            w.Resources.MergedDictionaries.Add(Theme);
            return w;
        }

        public static TextBlock Text(string s, double size = 14, bool bold = false, string color = "Ink") =>
            new TextBlock { Text = s, FontSize = size, FontWeight = bold ? FontWeights.Bold : FontWeights.Normal, Foreground = Brush(color), TextWrapping = TextWrapping.Wrap, VerticalAlignment = VerticalAlignment.Center };

        public static Button Button(string text, Action click, string style = null)
        {
            var b = new Button { Content = text, VerticalAlignment = VerticalAlignment.Center };
            if (style != null) b.Style = (Style)Theme[style];
            b.Click += (s, e) => click();
            return b;
        }

        public static CheckBox Switch(object source, string property, string name)
        {
            var c = new CheckBox { Style = (Style)Theme["Switch"] };
            System.Windows.Automation.AutomationProperties.SetName(c, name);
            c.SetBinding(CheckBox.IsCheckedProperty, new Binding(property) { Source = source, Mode = BindingMode.TwoWay });
            return c;
        }

        /// <summary>並排的選項。pick 在使用者按下時呼叫；回傳的動作用來更新目前選的是哪一個</summary>
        public static (FrameworkElement, Action<T>) Segments<T>(string name, IEnumerable<(T, string)> options, Action<T> pick)
        {
            var row = new StackPanel { Orientation = Orientation.Horizontal };
            System.Windows.Automation.AutomationProperties.SetName(row, name);
            var buttons = new List<(T, RadioButton)>();
            var group = Guid.NewGuid().ToString();
            foreach (var (value, text) in options)
            {
                var b = new RadioButton { Content = text, Style = (Style)Theme["Segment"], GroupName = group };
                b.Click += (s, e) => pick(value);
                buttons.Add((value, b));
                row.Children.Add(b);
            }
            var box = new Border { Child = row, Background = Brush("Card"), BorderBrush = Brush("Line"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(7), HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
            return (box, v => { foreach (var (value, b) in buttons) b.IsChecked = EqualityComparer<T>.Default.Equals(value, v); });
        }

        /// <summary>一列設定：左邊名稱，右邊控制項</summary>
        public static FrameworkElement Row(FrameworkElement label, FrameworkElement control)
        {
            var g = new DockPanel { MinHeight = 44, LastChildFill = true };
            if (control != null) { DockPanel.SetDock(control, Dock.Right); control.Margin = new Thickness(16, 6, 0, 6); g.Children.Add(control); }
            g.Children.Add(label);
            return g;
        }
        public static FrameworkElement Row(string label, FrameworkElement control) => Row(Text(label), control);

        /// <summary>白底的一組設定，列與列之間有分隔線</summary>
        public static FrameworkElement Card(string title, string footer, params FrameworkElement[] rows)
        {
            var list = new StackPanel();
            foreach (var r in rows)
            {
                if (list.Children.Count > 0)
                {
                    var line = new Border { Height = 1, Background = Brush("Line") };
                    line.SetBinding(UIElement.VisibilityProperty, new Binding(nameof(UIElement.Visibility)) { Source = r });   // 列收起來時，分隔線也收
                    list.Children.Add(line);
                }
                list.Children.Add(r);
            }
            var all = new StackPanel { Margin = new Thickness(0, 0, 0, 16) };
            if (title != null) { var t = Text(title, 13, true, "Dim"); t.Margin = new Thickness(4, 0, 0, 6); all.Children.Add(t); }
            all.Children.Add(new Border { Child = list, Background = Brush("Card"), BorderBrush = Brush("Line"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(9), Padding = new Thickness(16, 2, 16, 2) });
            if (footer != null) { var t = Text(footer, 12.5, false, "Dim"); t.Margin = new Thickness(4, 6, 4, 0); all.Children.Add(t); }
            return all;
        }

        public static StackPanel Stack(params FrameworkElement[] items)
        {
            var s = new StackPanel();
            foreach (var i in items) s.Children.Add(i);
            return s;
        }

        public static StackPanel Across(double gap, params FrameworkElement[] items)
        {
            var s = new StackPanel { Orientation = Orientation.Horizontal, VerticalAlignment = VerticalAlignment.Center };
            foreach (var i in items) { if (s.Children.Count > 0) i.Margin = new Thickness(gap, 0, 0, 0); s.Children.Add(i); }
            return s;
        }

        public static ImageSource Mascot(string face) => BitmapFrame.Create(new Uri("pack://application:,,,/MiaoMi;component/assets/" + face + ".png"));
        public static Image Picture(string face, double size) => new Image { Source = Mascot(face), Width = size, Height = size };

        public static IEnumerable<(AISource, string)> Sources(AIConfig c) => Enum.GetValues(typeof(AISource)).Cast<AISource>().Select(s => (s, c.Name(s)));
    }
}
