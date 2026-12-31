#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <msctf.h>
#include <olectl.h>
#include <ctffunc.h>
#include <wrl/client.h>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

template <class T> using Com = Microsoft::WRL::ComPtr<T>;

extern HINSTANCE g_module;
extern std::atomic<long> g_refs;   // 還活著的 COM 物件數，歸零才能卸載

// {5B0C2E0B-8C63-4F0E-9B1D-6A1F3C9E7A21}
inline constexpr GUID kClsid = {0x5b0c2e0b, 0x8c63, 0x4f0e, {0x9b, 0x1d, 0x6a, 0x1f, 0x3c, 0x9e, 0x7a, 0x21}};
// {A3D7F6C4-2B1E-4E55-8D0A-91C4E27B5F36}
inline constexpr GUID kProfile = {0xa3d7f6c4, 0x2b1e, 0x4e55, {0x8d, 0x0a, 0x91, 0xc4, 0xe2, 0x7b, 0x5f, 0x36}};
// {C81E4A9D-7F02-4B6B-A5E3-0D9B62F4173C}
inline constexpr GUID kAttribute = {0xc81e4a9d, 0x7f02, 0x4b6b, {0xa5, 0xe3, 0x0d, 0x9b, 0x62, 0xf4, 0x17, 0x3c}};
// {E2967B15-4D3A-4C8F-B07E-5C1A8E3D9F42}
inline constexpr GUID kCandidateUI = {0xe2967b15, 0x4d3a, 0x4c8f, {0xb0, 0x7e, 0x5c, 0x1a, 0x8e, 0x3d, 0x9f, 0x42}};
inline constexpr LANGID kLang = 0x0404;   // 繁體中文（台灣）

std::wstring wide(const std::string& utf8);
std::string utf8(const std::wstring& w);

/// COM 物件的參考計數
template <class... I> class Object : public I... {
public:
    Object() { g_refs++; }
    virtual ~Object() { g_refs--; }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override {
        long n = --refs_;
        if (!n) delete this;
        return n;
    }
private:
    std::atomic<long> refs_{1};
};
