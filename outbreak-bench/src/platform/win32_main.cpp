// Outbreak Bench - Windows entry point (x64 and ARM64).
// Creates the window, translates mouse / touch / keyboard input and runs the main loop around ob::App.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/cli.h"

// Hybrid-graphics laptops: ask the drivers for the fast GPU.  (Vulkan enumerates every GPU anyway; this keeps the
// discrete GPU awake and selected by the control panels' default profile.)
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace {

constexpr wchar_t kWindowClass[] = L"OutbreakBenchWindow";
constexpr WORD kIconId = 101;

std::string toUtf8(const wchar_t* w) {
  if (!w || !*w) return std::string();
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  if (n <= 1) return std::string();
  std::string s((size_t)n - 1, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
  return s;
}

std::wstring toWide(const std::string& s) {
  if (s.empty()) return std::wstring();
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
  if (n <= 1) return std::wstring();
  std::wstring w((size_t)n - 1, L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
  return w;
}

void messageBox(const std::string& text, bool error) {
  MessageBoxW(nullptr, toWide(text).c_str(), L"Outbreak Bench", MB_OK | (error ? MB_ICONERROR : MB_ICONINFORMATION));
}

template <class F>
F userProc(const char* module, const char* name) {
  HMODULE m = GetModuleHandleA(module);
  if (!m) m = LoadLibraryA(module);
  if (!m) return nullptr;
  return (F)(void*)GetProcAddress(m, name);
}

// ---- process settings -----------------------------------------------------------------------------------------------------
void setupProcess() {
  // DPI awareness (the manifest already asks for PerMonitorV2; this covers launchers that strip it)
  typedef BOOL(WINAPI * SetCtxFn)(HANDLE);
  if (SetCtxFn setCtx = userProc<SetCtxFn>("user32.dll", "SetProcessDpiAwarenessContext")) setCtx((HANDLE)-4);
  // no EcoQoS / power throttling: all worker threads must run at full speed on every kind of core
  struct PowerThrottling {
    ULONG version, controlMask, stateMask;
  };
  typedef BOOL(WINAPI * SetInfoFn)(HANDLE, int, LPVOID, DWORD);
  if (SetInfoFn setInfo = userProc<SetInfoFn>("kernel32.dll", "SetProcessInformation")) {
    PowerThrottling pt = {1, 1, 0};  // PROCESS_POWER_THROTTLING_CURRENT_VERSION, EXECUTION_SPEED, off
    setInfo(GetCurrentProcess(), 4 /* ProcessPowerThrottling */, &pt, sizeof pt);
  }
  // 1 ms timer resolution: accurate frame pacing in the menu
  typedef UINT(WINAPI * TimeFn)(UINT);
  if (TimeFn tb = userProc<TimeFn>("winmm.dll", "timeBeginPeriod")) tb(1);
  SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
}

std::string defaultDataDir() {
  wchar_t buf[MAX_PATH * 2];
  DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, (DWORD)(sizeof buf / sizeof buf[0]));
  std::string base;
  if (n > 0 && n < sizeof buf / sizeof buf[0]) {
    base = toUtf8(buf);
  } else {
    GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    base = toUtf8(buf);
    const size_t slash = base.find_last_of("\\/");
    base = slash == std::string::npos ? std::string(".") : base.substr(0, slash);
  }
  return base + "\\OutbreakBench";
}

UINT systemDpi() {
  typedef UINT(WINAPI * DpiFn)();
  if (DpiFn f = userProc<DpiFn>("user32.dll", "GetDpiForSystem")) return f();
  HDC dc = GetDC(nullptr);
  const int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
  if (dc) ReleaseDC(nullptr, dc);
  return dpi > 0 ? (UINT)dpi : 96u;
}

void adjustRect(RECT* r, DWORD style, DWORD exStyle, UINT dpi) {
  typedef BOOL(WINAPI * AdjFn)(LPRECT, DWORD, BOOL, DWORD, UINT);
  if (AdjFn f = userProc<AdjFn>("user32.dll", "AdjustWindowRectExForDpi")) f(r, style, FALSE, exStyle, dpi);
  else AdjustWindowRectEx(r, style, FALSE, exStyle);
}

// ---- window ---------------------------------------------------------------------------------------------------------------------
struct Host {
  ob::App* app = nullptr;
  HWND hwnd = nullptr;
  bool fullscreen = false;
  bool mouseDown = false;
  bool cursorHidden = false;
  ULONGLONG lastMove = 0;
  WINDOWPLACEMENT placement = {};
  LONG_PTR style = 0;
} g;

void toggleFullscreen(HWND hwnd) {
  if (!g.fullscreen) {
    g.placement.length = sizeof g.placement;
    GetWindowPlacement(hwnd, &g.placement);
    g.style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    MONITORINFO mi = {};
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) return;
    SetWindowLongPtrW(hwnd, GWL_STYLE, g.style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
    SetWindowPos(hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_NOOWNERZORDER | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    g.fullscreen = true;
  } else {
    SetWindowLongPtrW(hwnd, GWL_STYLE, g.style);
    SetWindowPlacement(hwnd, &g.placement);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    g.fullscreen = false;
  }
}

bool mapKey(WPARAM vk, ob::Key* out) {
  switch (vk) {
    case VK_RETURN: *out = ob::Key::Enter; return true;
    case VK_SPACE: *out = ob::Key::Space; return true;
    case VK_ESCAPE: *out = ob::Key::Escape; return true;
    case VK_LEFT: *out = ob::Key::Left; return true;
    case VK_RIGHT: *out = ob::Key::Right; return true;
    case VK_UP: *out = ob::Key::Up; return true;
    case VK_DOWN: *out = ob::Key::Down; return true;
    case VK_TAB: *out = ob::Key::Tab; return true;
    default: return false;
  }
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  ob::App* app = g.app;
  switch (msg) {
    case WM_SIZE:
      if (app) {
        if (wp == SIZE_MINIMIZED) app->resize(0, 0);
        else app->resize((ob::u32)LOWORD(lp), (ob::u32)HIWORD(lp));
      }
      return 0;
    case WM_GETMINMAXINFO: {
      MINMAXINFO* mm = (MINMAXINFO*)lp;
      mm->ptMinTrackSize.x = 480;
      mm->ptMinTrackSize.y = 300;
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      BeginPaint(hwnd, &ps);
      EndPaint(hwnd, &ps);
      return 0;
    }
    case WM_DPICHANGED:
      if (!g.fullscreen) {
        const RECT* r = (const RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
      }
      return 0;
    case WM_SETCURSOR:
      if (LOWORD(lp) == HTCLIENT && g.cursorHidden) {
        SetCursor(nullptr);
        return TRUE;
      }
      break;
    case WM_SYSCOMMAND: {
      const WPARAM cmd = wp & 0xFFF0;
      if (cmd == SC_KEYMENU || cmd == SC_SCREENSAVE || cmd == SC_MONITORPOWER) return 0;  // Alt must not freeze the loop
      break;
    }
    case WM_LBUTTONDOWN:
      if (app) {
        SetCapture(hwnd);
        g.mouseDown = true;
        app->pointer(0, ob::PointerPhase::Down, (float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
      }
      return 0;
    case WM_LBUTTONUP:
      if (app) {
        g.mouseDown = false;
        if (GetCapture() == hwnd) ReleaseCapture();
        app->pointer(0, ob::PointerPhase::Up, (float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
      }
      return 0;
    case WM_MOUSEMOVE:
      g.lastMove = GetTickCount64();
      if (g.cursorHidden) g.cursorHidden = false;
      if (app) app->pointer(0, ob::PointerPhase::Move, (float)GET_X_LPARAM(lp), (float)GET_Y_LPARAM(lp));
      return 0;
    case WM_CAPTURECHANGED:
      if (app && g.mouseDown) {
        g.mouseDown = false;
        app->pointer(0, ob::PointerPhase::Cancel, 0.f, 0.f);
      }
      return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
      const bool repeat = (lp & (1 << 30)) != 0;
      const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
      if (wp == VK_F11 || (wp == VK_RETURN && alt)) {
        if (!repeat) toggleFullscreen(hwnd);
        return 0;
      }
      ob::Key k;
      if (app && mapKey(wp, &k)) {
        // Enter / Space / Escape act once per key press; the arrows repeat while held
        const bool arrow = (k == ob::Key::Left || k == ob::Key::Right || k == ob::Key::Up || k == ob::Key::Down);
        if (!repeat || arrow) app->key(k);
        return 0;
      }
      break;
    }
    case WM_CLOSE:
      // the Vulkan surface has to go before its window
      if (app) app->clearWindow();
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      g.hwnd = nullptr;
      PostQuitMessage(0);
      return 0;
    default: break;
  }
  return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND createMainWindow(HINSTANCE inst, const ob::AppOptions& opt) {
  WNDCLASSEXW wc = {};
  wc.cbSize = sizeof wc;
  wc.style = CS_HREDRAW | CS_VREDRAW;
  wc.lpfnWndProc = wndProc;
  wc.hInstance = inst;
  wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(kIconId));
  wc.hIconSm = wc.hIcon;
  wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
  wc.lpszClassName = kWindowClass;
  if (!RegisterClassExW(&wc)) return nullptr;

  const DWORD style = WS_OVERLAPPEDWINDOW, exStyle = WS_EX_APPWINDOW;
  const UINT dpi = systemDpi();
  int cw = (int)opt.offscreenW, ch = (int)opt.offscreenH;
  if (cw == 1280 && ch == 720) {  // default size: scale with the display
    cw = MulDiv(cw, (int)dpi, 96);
    ch = MulDiv(ch, (int)dpi, 96);
  }
  RECT work = {0, 0, 1920, 1080};
  SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
  RECT r = {0, 0, cw, ch};
  adjustRect(&r, style, exStyle, dpi);
  int w = r.right - r.left, h = r.bottom - r.top;
  const int maxW = work.right - work.left, maxH = work.bottom - work.top;
  if (w > maxW || h > maxH) {  // keep the 16:9 client area inside the work area
    const double k = std::min((double)maxW / (double)w, (double)maxH / (double)h);
    cw = std::max(480, (int)((double)cw * k));
    ch = std::max(300, (int)((double)ch * k));
    r = {0, 0, cw, ch};
    adjustRect(&r, style, exStyle, dpi);
    w = r.right - r.left;
    h = r.bottom - r.top;
  }
  const int x = work.left + (maxW - w) / 2, y = work.top + (maxH - h) / 2;
  return CreateWindowExW(exStyle, kWindowClass, L"Outbreak Bench", style, x, y, w, h, nullptr, nullptr, inst, nullptr);
}

// "Copy" button of the result screen
void copyToClipboard(const std::string& utf8) {
  std::wstring w;
  for (wchar_t c : toWide(utf8)) {  // Windows text uses CR LF
    if (c == L'\n') w += L'\r';
    w += c;
  }
  if (!OpenClipboard(g.hwnd)) return;
  EmptyClipboard();
  HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
  if (mem) {
    void* p = GlobalLock(mem);
    if (p) {
      std::memcpy(p, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
      GlobalUnlock(mem);
      if (!SetClipboardData(CF_UNICODETEXT, mem)) GlobalFree(mem);
    } else {
      GlobalFree(mem);
    }
  }
  CloseClipboard();
}

void updateCursorVisibility(const ob::App& app) {
  // hide the pointer while a test runs and the mouse has been still for a moment
  const bool hide = app.testRunning() && GetTickCount64() - g.lastMove > 1500;
  if (hide != g.cursorHidden) {
    g.cursorHidden = hide;
    POINT p;
    if (GetCursorPos(&p)) {
      RECT rc;
      GetClientRect(g.hwnd, &rc);
      POINT cp = p;
      ScreenToClient(g.hwnd, &cp);
      if (PtInRect(&rc, cp)) SetCursor(hide ? nullptr : LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
    }
  }
}

}  // namespace

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
  // ---- command line (UTF-8) ----
  int argc = 0;
  LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::vector<std::string> args;
  for (int i = 1; i < argc; i++) args.push_back(toUtf8(argvW[i]));
  if (argvW) LocalFree(argvW);

  ob::AppOptions opt;
  std::string msg;
  if (!ob::parseCommandLine(args, &opt, &msg)) {
    const bool help = msg.rfind("Outbreak Bench options", 0) == 0;
    messageBox(msg, !help);
    return help ? 0 : 2;
  }
  if (opt.dataDir.empty()) opt.dataDir = defaultDataDir();
  setupProcess();

  ob::App app;
  std::string err;
  if (!app.init(opt, &err)) {
    messageBox("Outbreak Bench を開始できません。\n\n" + err +
                   "\n\nVulkan 1.0 に対応したグラフィックスドライバが必要です。ドライバを最新版に更新してください。",
               true);
    SetThreadExecutionState(ES_CONTINUOUS);
    return 1;
  }

  if (opt.headless) {  // no window: render offscreen (automation)
    while (app.frame()) {
    }
    const int code = app.exitCode();
    if (code != 0) messageBox(app.fatalMessage(), true);
    app.shutdown();
    SetThreadExecutionState(ES_CONTINUOUS);
    return code;
  }

  g.app = &app;
  HWND hwnd = createMainWindow(inst, opt);
  if (!hwnd) {
    messageBox("ウィンドウを作成できません。", true);
    app.shutdown();
    return 1;
  }
  g.hwnd = hwnd;
  g.lastMove = GetTickCount64();
  app.setExportHandler(copyToClipboard, "結果をコピー");
  {
    RECT rc;
    GetClientRect(hwnd, &rc);
    ob::NativeWindow nw;
    nw.handle0 = inst;
    nw.handle1 = hwnd;
    app.setWindow(nw, (ob::u32)(rc.right - rc.left), (ob::u32)(rc.bottom - rc.top));
  }
  ShowWindow(hwnd, SW_SHOW);
  SetForegroundWindow(hwnd);
  if (opt.fullscreen) toggleFullscreen(hwnd);

  bool running = true;
  while (running) {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      if (m.message == WM_QUIT) {
        running = false;
        break;
      }
      DispatchMessageW(&m);
    }
    if (!running) break;
    updateCursorVisibility(app);
    if (!app.frame()) break;
  }

  app.clearWindow();
  if (g.hwnd) DestroyWindow(g.hwnd);
  g.app = nullptr;
  const bool showMessage = app.needsExternalMessage();
  const std::string fatalMessage = app.fatalMessage();
  const int code = app.exitCode();
  app.shutdown();
  SetThreadExecutionState(ES_CONTINUOUS);
  if (showMessage) messageBox("Outbreak Bench を続行できません。\n\n" + fatalMessage, true);
  return code;
}
