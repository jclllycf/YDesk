// YDesk Toolkit: the small control window that works even when YDesk's own UI is stuck (like the Windhawk
// Toolkit). `ydesk.exe --toolkit` is a separate, short-lived process with a plain Win32 window: no GPU, no
// hooks, no modules. It is opened by Ctrl+Win+Y (registered by the recovery guardian, which is a separate
// process too) and from the YDesk menu.
//   Open YDesk settings | Loaded modules | Exit YDesk | Safe mode (or back to normal) | Close Toolkit
// Safe mode = YDesk without any PowerToys module, extra hook or native add-on (safe_mode.h). It never changes
// settings.ini, so leaving it restores everything. Anything YDesk registered with Windows on request (Explorer
// right-click tools, preview handlers, Command Palette, classic menu) stays until it is switched off in Settings.
#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <string>
#include <vector>
#include "dock.h"
#include "log.h"
#include "productivity_tools.h"
#include "safe_mode.h"
#include "soft_art.h"

namespace ydesk {
inline constexpr wchar_t kToolkitClass[] = L"YDeskToolkit";
inline constexpr int kToolkitHotkey = 0x5954;  // 'YT'

namespace toolkit_detail {
enum { kOpen = 1, kModules, kExit, kSafe, kClose };

inline void StartYDeskArgs(std::wstring const& args, DWORD afterPid = 0) {
    wchar_t exe[MAX_PATH]{}; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(exe) + L"\"" + (afterPid ? L" --after " + std::to_wstring(afterPid) : L"") + (args.empty() ? L"" : L" " + args);
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    if (CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

inline DWORD RunningDockPid() {
    HWND dock = FindWindowW(Dock::kClassName, nullptr); DWORD pid = 0;
    if (dock) GetWindowThreadProcessId(dock, &pid);
    return pid;
}

inline std::wstring ModulesText() {
    auto path = SettingsPath(); path.resize(path.find_last_of(L'\\') + 1); path += L"modules-state.json";
    std::string json; HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) { char buf[8192]; DWORD got = 0; while (ReadFile(f, buf, sizeof(buf), &got, nullptr) && got) json.append(buf, got); CloseHandle(f); }
    if (SafeModeActive()) return ToolText(L"Safe mode: no module is loaded.", L"安全模式：没有加载任何模块。");
    if (json.empty()) return ToolText(L"No module report yet. YDesk may not be running.", L"还没有模块报告，YDesk 可能没有运行。");
    std::wstring text;
    for (size_t at = 0; (at = json.find("\"id\":\"", at)) != std::string::npos;) {
        at += 6; size_t end = json.find('"', at); std::string id = json.substr(at, end - at);
        size_t stateAt = json.find("\"state\":\"", end); std::string state = stateAt == std::string::npos ? "" : json.substr(stateAt + 9, json.find('"', stateAt + 9) - stateAt - 9);
        size_t memAt = json.find("\"privateBytes\":", end); long long mem = memAt == std::string::npos ? 0 : atoll(json.c_str() + memAt + 15);
        text += std::wstring(id.begin(), id.end()) + L"  -  " + std::wstring(state.begin(), state.end());
        if (mem) text += L"  " + std::to_wstring((mem + 524288) / 1048576) + L" MB";
        text += L"\n";
    }
    return text.empty() ? std::wstring(ToolText(L"No modules.", L"没有模块。")) : text;
}

inline LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case kOpen:
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) { DWORD pid = RunningDockPid(); AllowSetForegroundWindow(pid); PostMessageW(dock, Dock::kSettingsMessage, 0, 0); }
            else StartYDeskArgs(L"--settings");
            DestroyWindow(hwnd); return 0;
        case kModules:
            MessageBoxW(hwnd, ModulesText().c_str(), ToolText(L"Loaded modules", L"已加载的模块"), MB_OK | MB_ICONINFORMATION);
            return 0;
        case kExit:
            if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0);  // YDesk puts the Windows taskbar back itself
            DestroyWindow(hwnd); return 0;
        case kSafe: {
            bool safe = SafeModeActive();
            if (MessageBoxW(hwnd, safe ? ToolText(L"Restart YDesk in normal mode?", L"以正常模式重新启动 YDesk？") :
                                         ToolText(L"Restart YDesk in safe mode? PowerToys modules and add-ons stay off until you restart normally. Your settings are not changed.",
                                                  L"以安全模式重新启动 YDesk？PowerToys 模块和附加功能会保持关闭，直到你以正常模式重启。你的设置不会被改变。"),
                            L"YDesk Toolkit", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
            DWORD pid = RunningDockPid();
            if (pid) { StartYDeskArgs(safe ? L"" : L"--safe-mode", pid); if (HWND dock = FindWindowW(Dock::kClassName, nullptr)) PostMessageW(dock, WM_CLOSE, 0, 0); }
            else StartYDeskArgs(safe ? L"" : L"--safe-mode");
            DestroyWindow(hwnd); return 0;
        }
        case kClose: DestroyWindow(hwnd); return 0;
        }
        break;
    case WM_KEYDOWN: if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; } break;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}
}  // namespace toolkit_detail


// ---- the window: one dark card drawn with Direct2D (no GPU service, no composition: it must open when YDesk is stuck) ----
namespace toolkit_ui {
struct Row { int id; wchar_t const* art; wchar_t const* en; wchar_t const* zh; wchar_t key; bool danger; };
struct State {
    ID2D1Factory* d2d = nullptr; IDWriteFactory* dw = nullptr; ID2D1HwndRenderTarget* rt = nullptr; IWICImagingFactory* wic = nullptr;
    IDWriteTextFormat *title = nullptr, *label = nullptr, *small = nullptr, *icon = nullptr, *keycap = nullptr;
    std::vector<Row> rows; int hover = -1, pressed = -1; bool trackingLeave = false, safe = false, closeHover = false;
    float dpi = 96;
};
inline float Scale(State const& s) { return s.dpi / 96.0f; }
inline constexpr float kWidth = 380, kHeaderH = 64, kStatusH = 34, kRowH = 52, kGap = 8, kPad = 16;
inline float RowTop(int i) { return kHeaderH + kStatusH + 22 + i * (kRowH + kGap); }
inline float TotalHeight(State const& s) { return RowTop(static_cast<int>(s.rows.size())) + kPad - kGap + 4; }

inline D2D1_COLOR_F Col(unsigned rgb, float a = 1) { return D2D1::ColorF(rgb, a); }

inline int RowAt(State const& s, float x, float y) {  // DIPs
    if (x < kPad || x > kWidth - kPad) return -1;
    for (int i = 0; i < static_cast<int>(s.rows.size()); ++i) if (y >= RowTop(i) && y < RowTop(i) + kRowH) return i;
    return -1;
}
inline bool OverClose(float x, float y) { return x >= kWidth - 52 && x < kWidth - 12 && y >= 12 && y < 52; }

inline void EnsureTarget(HWND hwnd, State& s) {
    if (s.rt) return;
    RECT rc; GetClientRect(hwnd, &rc);
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(); props.dpiX = s.dpi; props.dpiY = s.dpi;
    s.d2d->CreateHwndRenderTarget(props, D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top)), &s.rt);
}

inline void Draw(HWND hwnd, State& s) {
    EnsureTarget(hwnd, s); if (!s.rt) return;
    s.rt->BeginDraw();
    // YDesk's look in plain Direct2D (no composition: this window has to open when YDesk's own renderer is stuck): the
    // soft grey glass plate of Settings, a sheen along the top, a hairline rim, rounded plates, the YDesk blue.
    s.rt->Clear(Col(0x38383D));
    ID2D1SolidColorBrush* brush = nullptr; s.rt->CreateSolidColorBrush(Col(0xFFFFFF), &brush);
    auto fill = [&](D2D1_RECT_F r, float radius, D2D1_COLOR_F c) { brush->SetColor(c); s.rt->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush); };
    auto rim = [&](D2D1_RECT_F r, float radius, D2D1_COLOR_F c, float w = 1.0f) { brush->SetColor(c); s.rt->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), brush, w); };
    auto text = [&](IDWriteTextFormat* f, std::wstring const& t, D2D1_RECT_F r, D2D1_COLOR_F c) { brush->SetColor(c); s.rt->DrawText(t.c_str(), static_cast<UINT32>(t.size()), f, r, brush, D2D1_DRAW_TEXT_OPTIONS_NONE); };
    auto art = [&](wchar_t const* name, float x, float y, float size) {
        auto pixels = SoftArtPixels(s.wic, name, static_cast<int>(std::ceil(size * Scale(s))));
        ID2D1Bitmap* bitmap = nullptr;
        if (pixels && SUCCEEDED(s.rt->CreateBitmapFromWicBitmap(pixels.get(), nullptr, &bitmap))) { s.rt->DrawBitmap(bitmap, D2D1::RectF(x, y, x + size, y + size)); bitmap->Release(); }
    };
    float height = TotalHeight(s);
    {   // the sheen: light from the top edge fading out
        D2D1_GRADIENT_STOP stops[2] = {{0.0f, Col(0xFFFFFF, 0.16f)}, {1.0f, Col(0xFFFFFF, 0.0f)}};
        ID2D1GradientStopCollection* collection = nullptr; ID2D1LinearGradientBrush* sheen = nullptr;
        if (SUCCEEDED(s.rt->CreateGradientStopCollection(stops, 2, &collection)) &&
            SUCCEEDED(s.rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(0, height * 0.55f)), collection, &sheen))) {
            s.rt->FillRectangle(D2D1::RectF(0, 0, kWidth, height * 0.55f), sheen);
        }
        if (sheen) sheen->Release();
        if (collection) collection->Release();
    }
    rim(D2D1::RectF(0.5f, 0.5f, kWidth - 0.5f, height - 0.5f), 12, Col(0xFFFFFF, 0.22f));
    // Header: blue badge, title, close.
    art(L"toolkit", kPad - 2, 14, 37);
    text(s.title, L"YDesk Toolkit", D2D1::RectF(kPad + 44, 10, kWidth - 60, 38), Col(0xFFFFFF));
    text(s.small, ToolText(L"Control and recovery", L"控制与恢复"), D2D1::RectF(kPad + 44, 36, kWidth - 60, 58), Col(0xFFFFFF, 0.62f));
    if (s.closeHover) fill(D2D1::RectF(kWidth - 52, 14, kWidth - 14, 50), 10, Col(0xFF453A, 0.9f));
    text(s.icon, L"\xE711", D2D1::RectF(kWidth - 52, 14, kWidth - 14, 50), Col(0xFFFFFF, s.closeHover ? 1.0f : 0.75f));
    fill(D2D1::RectF(kPad, kHeaderH - 1, kWidth - kPad, kHeaderH), 0, Col(0xFFFFFF, 0.10f));
    // Status pill.
    D2D1_RECT_F pill = D2D1::RectF(kPad, kHeaderH + 14, kWidth - kPad, kHeaderH + 14 + kStatusH - 6);
    fill(pill, 14, s.safe ? Col(0xFF9F0A, 0.20f) : Col(0x30D158, 0.18f));
    rim(pill, 14, s.safe ? Col(0xFF9F0A, 0.35f) : Col(0x30D158, 0.30f));
    brush->SetColor(s.safe ? Col(0xFF9F0A) : Col(0x30D158)); s.rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(pill.left + 16, (pill.top + pill.bottom) / 2), 4.5f, 4.5f), brush);
    text(s.label, s.safe ? ToolText(L"Safe mode: modules and add-ons are off", L"安全模式：模块和附加功能已关闭") : ToolText(L"YDesk is running normally", L"YDesk 正常运行"),
         D2D1::RectF(pill.left + 32, pill.top, pill.right - 8, pill.bottom), Col(0xFFFFFF, 0.92f));
    // Rows.
    for (int i = 0; i < static_cast<int>(s.rows.size()); ++i) {
        auto const& row = s.rows[i];
        D2D1_RECT_F r = D2D1::RectF(kPad, RowTop(i), kWidth - kPad, RowTop(i) + kRowH);
        bool hot = s.hover == i, down = s.pressed == i;
        D2D1_COLOR_F base = row.danger ? Col(0xFF9A90, hot ? (down ? 0.30f : 0.22f) : 0.12f) : Col(0xFFFFFF, hot ? (down ? 0.26f : 0.19f) : 0.10f);
        fill(r, 20, base);
        rim(r, 20, row.danger ? Col(0xFF9A90, hot ? 0.34f : 0.16f) : Col(0xFFFFFF, hot ? 0.30f : 0.14f));
        D2D1_RECT_F badge = D2D1::RectF(r.left + 11, r.top + 10, r.left + 43, r.top + 42);
        art(row.art, badge.left - 1, badge.top - 1, 34);
        text(s.label, ToolText(row.en, row.zh), D2D1::RectF(r.left + 58, r.top, r.right - 56, r.bottom), row.danger ? Col(0xFFD1CE) : Col(0xFFFFFF, 0.96f));
        D2D1_RECT_F cap = D2D1::RectF(r.right - 40, r.top + 15, r.right - 12, r.top + 37);
        fill(cap, 8, Col(0x000000, 0.22f)); rim(cap, 8, Col(0xFFFFFF, 0.14f));
        wchar_t k[2] = {row.key, 0}; text(s.keycap, k, cap, Col(0xFFFFFF, 0.75f));
    }
    brush->Release();
    if (s.rt->EndDraw() == D2DERR_RECREATE_TARGET) { s.rt->Release(); s.rt = nullptr; }
}

inline LRESULT CALLBACK Proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    auto dip = [&](LPARAM l, float& x, float& y) { x = GET_X_LPARAM(l) / Scale(*s); y = GET_Y_LPARAM(l) / Scale(*s); };
    switch (message) {
    case WM_NCHITTEST: {
        if (!s) break;
        POINT pt{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; ScreenToClient(hwnd, &pt);
        float x = pt.x / Scale(*s), y = pt.y / Scale(*s);
        if (y < kHeaderH && !OverClose(x, y)) return HTCAPTION;
        return HTCLIENT;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT ps; BeginPaint(hwnd, &ps); if (s) Draw(hwnd, *s); EndPaint(hwnd, &ps); return 0; }
    case WM_SIZE: if (s && s->rt) s->rt->Resize(D2D1::SizeU(LOWORD(lp), HIWORD(lp))); return 0;
    case WM_MOUSEMOVE: {
        if (!s) break; float x, y; dip(lp, x, y);
        int hover = RowAt(*s, x, y); bool close = OverClose(x, y);
        if (!s->trackingLeave) { TRACKMOUSEEVENT t{sizeof(t), TME_LEAVE, hwnd, 0}; TrackMouseEvent(&t); s->trackingLeave = true; }
        if (hover != s->hover || close != s->closeHover) { s->hover = hover; s->closeHover = close; InvalidateRect(hwnd, nullptr, FALSE); }
        SetCursor(LoadCursorW(nullptr, (hover >= 0 || close) ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_MOUSELEAVE: if (s) { s->trackingLeave = false; s->hover = -1; s->pressed = -1; s->closeHover = false; InvalidateRect(hwnd, nullptr, FALSE); } return 0;
    case WM_LBUTTONDOWN: if (s) { float x, y; dip(lp, x, y); s->pressed = RowAt(*s, x, y); SetCapture(hwnd); InvalidateRect(hwnd, nullptr, FALSE); } return 0;
    case WM_LBUTTONUP: {
        if (!s) break; ReleaseCapture(); float x, y; dip(lp, x, y);
        int at = RowAt(*s, x, y), was = s->pressed; s->pressed = -1; InvalidateRect(hwnd, nullptr, FALSE);
        if (OverClose(x, y)) { DestroyWindow(hwnd); return 0; }
        if (at >= 0 && at == was) SendMessageW(hwnd, WM_COMMAND, s->rows[at].id, 0);
        return 0;
    }
    case WM_KEYDOWN: {
        if (!s) break;
        if (wp == VK_ESCAPE) { DestroyWindow(hwnd); return 0; }
        wchar_t key = static_cast<wchar_t>(towupper(static_cast<wint_t>(wp)));
        for (auto const& row : s->rows) if (row.key == key) { SendMessageW(hwnd, WM_COMMAND, row.id, 0); return 0; }
        break;
    }
    }
    return toolkit_detail::Proc(hwnd, message, wp, lp);  // commands (WM_COMMAND), destroy
}
}  // namespace toolkit_ui

// The running YDesk shows the Toolkit in its own glass (toolkit_glass.h). True when it answered and took the request.
inline bool AskRunningYDesk() {
    HWND bar = FindWindowW(L"YDeskStatusBar", nullptr);  // (StatusBar::kClassName)
    if (!bar) return false;
    DWORD pid = 0; GetWindowThreadProcessId(bar, &pid); AllowSetForegroundWindow(pid);
    DWORD_PTR accepted = 0;
    return SendMessageTimeoutW(bar, WM_APP + 44 /*StatusBar::kShowPanelMessage*/, 8, 0,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 700, &accepted) && accepted != 0;
}

inline int RunToolkit(HINSTANCE instance, bool forcePlain = false) {
    if (!forcePlain && AskRunningYDesk()) return 0;
    HANDLE single = CreateMutexW(nullptr, TRUE, L"Local\\YDesk.Toolkit");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {  // already open: bring it to the front
        if (HWND open = FindWindowW(kToolkitClass, nullptr)) { ShowWindow(open, SW_SHOW); SetForegroundWindow(open); }
        CloseHandle(single);
        return 0;
    }
    toolkit_ui::State state; state.safe = SafeModeActive(); state.dpi = static_cast<float>(GetDpiForSystem());
    using namespace toolkit_detail;
    state.rows = {{kOpen, L"settings", L"Open YDesk settings", L"打开 YDesk 设置", L'O', false}, {kModules, L"modules", L"Loaded modules", L"已加载的模块", L'M', false},
                  {kSafe, L"safe", state.safe ? L"Leave safe mode" : L"Safe mode", state.safe ? L"退出安全模式" : L"安全模式", L'S', false},
                  {kExit, L"power", L"Exit YDesk", L"退出 YDesk", L'E', true}, {kClose, L"close", L"Close Toolkit", L"关闭 Toolkit", L'C', false}};
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &state.d2d);
    (void)CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    (void)CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWICImagingFactory), reinterpret_cast<void**>(&state.wic));
    DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&state.dw));
    auto format = [&](wchar_t const* family, float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        IDWriteTextFormat* f = nullptr; state.dw->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
        if (f) { f->SetTextAlignment(align); f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER); f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP); }
        return f; };
    bool zh = wcsncmp(ToolText(L"en", L"zh"), L"zh", 2) == 0;  // (Chinese in Microsoft YaHei UI, as the rest of YDesk)
    state.title = format(zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Display", 17, zh ? DWRITE_FONT_WEIGHT_NORMAL : DWRITE_FONT_WEIGHT_SEMI_BOLD);
    state.label = format(zh ? L"Microsoft YaHei UI" : L"Segoe UI Variable Text", 14, DWRITE_FONT_WEIGHT_NORMAL);
    state.small = format(zh ? L"Microsoft YaHei UI Light" : L"Segoe UI Variable Text", 11.5f, DWRITE_FONT_WEIGHT_NORMAL);
    state.icon = format(L"Segoe Fluent Icons", 16, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_TEXT_ALIGNMENT_CENTER);
    state.keycap = format(L"Segoe UI Variable Text", 11.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER);

    WNDCLASSW wc{}; wc.lpfnWndProc = toolkit_ui::Proc; wc.hInstance = instance; wc.lpszClassName = kToolkitClass; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&wc);
    float scale = toolkit_ui::Scale(state);
    int width = static_cast<int>(toolkit_ui::kWidth * scale), height = static_cast<int>(toolkit_ui::TotalHeight(state) * scale);
    RECT work{}; SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kToolkitClass, L"YDesk Toolkit", WS_POPUP, (work.left + work.right - width) / 2, (work.top + work.bottom - height) / 2, width, height, nullptr, nullptr, instance, nullptr);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&state));
    int corner = 2; DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE: round*/, &corner, sizeof(corner));
    COLORREF border = 0xFFFFFFFE; DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR: none, the rim is drawn*/, &border, sizeof(border));
    BOOL dark = TRUE; DwmSetWindowAttribute(hwnd, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    ShowWindow(hwnd, SW_SHOW);
    if (!IsWindowVisible(hwnd)) SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    SetForegroundWindow(hwnd);
    Log(L"Toolkit: standalone recovery window");
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (state.rt) state.rt->Release();
    for (auto* f : {state.title, state.label, state.small, state.icon, state.keycap}) if (f) f->Release();
    if (state.wic) state.wic->Release();
    if (state.dw) state.dw->Release();
    if (state.d2d) state.d2d->Release();
    CloseHandle(single);
    return 0;
}
}  // namespace ydesk
