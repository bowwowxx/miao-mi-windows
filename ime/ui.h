#pragma once
// 選字窗、貓娘、泡泡與提示。都是不搶焦點的透明視窗，用 Direct2D 畫。
#include "common.h"
#include "coach.h"
#include "keys.h"
#include "shared.h"
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

/// 目前時間（秒）
double seconds();

class Overlay {
public:
    virtual ~Overlay() { destroy(); }
    void destroy();
    bool visible() const { return hwnd_ && shown_; }
    void hide();
    HWND hwnd() const { return hwnd_; }
    static void unregister();
    const miaomi::Rect& frame() const { return frame_; }
protected:
    using Paint = std::function<void(ID2D1RenderTarget*)>;
    /// frame 是實際像素，畫圖時用 DIP 座標（已依 scale 放大）
    void present(HWND owner, const miaomi::Rect& frame, float scale, const Paint& paint, float alpha = 1);
    void move(int x, int y);
    virtual bool clickThrough() const { return true; }
    virtual LRESULT message(UINT m, WPARAM w, LPARAM l);
    HWND hwnd_ = nullptr;
    miaomi::Rect frame_;
private:
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l);
    HWND owner_ = nullptr;
    bool shown_ = false;
    Com<ID2D1DCRenderTarget> target_;
};

struct Screen { miaomi::Rect work; float scale; };
Screen screenAt(POINT p);

class CandidateWindow : public Overlay {
public:
    struct State {
        std::vector<std::string> items;   // 目前這一頁
        std::string keys, composing, mode;
        int highlight = -1;               // 這一頁的第幾個，-1＝不反白
        size_t page = 0, pages = 1;
        bool numbered = true;
    };
    /// caret：游標位置（螢幕座標），空的就固定在螢幕下方
    void show(HWND owner, const State& s, const Settings& set, const miaomi::Rect* caret);
    bool above() const { return above_; }
    const Screen& screen() const { return screen_; }
    std::function<void(size_t)> onSelect;
    std::function<void()> onMoved;
private:
    bool clickThrough() const override { return false; }
    LRESULT message(UINT m, WPARAM w, LPARAM l) override;
    std::vector<D2D1_RECT_F> hits_;
    Screen screen_{};
    bool above_ = false, fixed_ = false, dragging_ = false, down_ = false;
    POINT grab_{};
};

class Bubble : public Overlay {
public:
    void set(const miaomi::Lesson& l) { lesson_ = l; }
    bool place(HWND owner, const miaomi::Rect& cat, const miaomi::Rect& panel, const Screen& s, bool growUp);
private:
    miaomi::Lesson lesson_;
};

class Mascot : public Overlay {
public:
    /// 選字窗更新了（＝一次按鍵）
    void follow(HWND owner, const CandidateWindow& panel, bool fixed);
    void reposition(const CandidateWindow& panel, bool fixed);
    /// 送字也算一次按鍵，但不會讓貓娘出現
    void committed();
    void panelClosed(bool fixed);
    /// 她不在場或泡泡放不下時回傳 false
    bool say(const miaomi::Lesson& l);
    void dismiss();
private:
    LRESULT message(UINT m, WPARAM w, LPARAM l) override;
    void refresh();
    void draw();
    miaomi::MascotMood mood_;
    Bubble bubble_;
    HWND ownerWnd_ = nullptr;
    miaomi::Rect panel_, spot_;
    Screen screen_{};
    bool growUp_ = false, open_ = false;
    double hideAt_ = 0, speechUntil_ = 0;
    miaomi::Face speechFace_ = miaomi::Face::typing, drawn_ = miaomi::Face::idle;
};

/// 螢幕中央的提示
class Toast : public Overlay {
public:
    Toast(float size, int offset) : size_(size), offset_(offset) {}
    void show(const std::string& text, double secs);
private:
    LRESULT message(UINT m, WPARAM w, LPARAM l) override;
    float size_;
    int offset_;
};

/// 工作列的「中／英」圖示
HICON modeIcon(bool english);
