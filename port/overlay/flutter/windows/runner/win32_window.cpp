#include "win32_window.h"

#include <dwmapi.h>
#include <flutter_windows.h>

#include "resource.h"

namespace {

/// Window attribute that enables dark mode window decorations.
///
/// Redefined in case the developer's machine has a Windows SDK older than
/// version 10.0.22000.0.
/// See: https://docs.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif

constexpr const wchar_t kWindowClassName[] = L"FLUTTER_RUNNER_WIN32_WINDOW";

/// Registry key for app theme preference.
///
/// A value of 0 indicates apps should use dark mode. A non-zero or missing
/// value indicates apps should use light mode.
constexpr const wchar_t kGetPreferredBrightnessRegKey[] =
  L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr const wchar_t kGetPreferredBrightnessRegValue[] = L"AppsUseLightTheme";

// The number of Win32Window objects that currently exist.
static int g_active_window_count = 0;

using EnableNonClientDpiScaling = BOOL __stdcall(HWND hwnd);

// Scale helper to convert logical scaler values to physical using passed in
// scale factor
int Scale(int source, double scale_factor) {
  return static_cast<int>(source * scale_factor);
}

// A window whose requested size does not fit with room to spare is capped at this share of
// its monitor's work area, leaving its frame and the taskbar visible around it.
constexpr double kMaxWorkAreaShare = 0.92;

// Logical pixels kept free around a window that already fits, so it does not sit flush
// against the edge of the work area.
constexpr int kWorkAreaMargin = 8;

// The smallest outer window size worth shrinking to, matching the Mac window's minSize.
// A monitor whose safe share is smaller than this gives up some margin rather than shrink
// further, but never extends past the work area.
constexpr int kMinWindowWidth = 720;
constexpr int kMinWindowHeight = 520;

// Clamps |value| into the inclusive range [|low|, |high|]; an empty range yields |low|.
LONG ClampLong(LONG value, LONG low, LONG high) {
  if (high < low) {
    return low;
  }
  if (value < low) {
    return low;
  }
  if (value > high) {
    return high;
  }
  return value;
}

// Returns the length a window may take along one axis: its request while that fits |share|
// of the work area, otherwise that share. A small work area keeps the minimum length when
// it can, and the work area itself is always the hard limit.
LONG FitWorkAreaDimension(LONG requested, LONG work, LONG minimum, double share) {
  if (work <= 0) {
    return requested > 0 ? requested : 1;
  }
  LONG cap = static_cast<LONG>(work * share);
  if (minimum > cap) {
    cap = minimum < work ? minimum : work;
  }
  if (cap < 1) {
    cap = 1;
  }
  return requested > cap ? cap : requested;
}

// Fits a window rectangle |desired| into the work area |work|. A window that already fits
// with |margin| to spare is left alone; one that has to shrink is centered, and one that
// only hangs off an edge is slid inside. |minimum| is the smallest useful outer size at
// the monitor's DPI, |share| the most of the work area it may take, and |work| is the hard
// limit.
RECT FitWindowRect(const RECT& desired, const RECT& work, LONG minimum_width,
                   LONG minimum_height, LONG margin, double share) {
  if (desired.left >= work.left + margin &&
      desired.top >= work.top + margin &&
      desired.right <= work.right - margin &&
      desired.bottom <= work.bottom - margin) {
    return desired;
  }
  const LONG work_width = work.right - work.left;
  const LONG work_height = work.bottom - work.top;
  const LONG requested_width = desired.right - desired.left;
  const LONG requested_height = desired.bottom - desired.top;
  const LONG width =
      FitWorkAreaDimension(requested_width, work_width, minimum_width, share);
  const LONG height =
      FitWorkAreaDimension(requested_height, work_height, minimum_height, share);
  RECT result = {0, 0, width, height};
  if (width != requested_width || height != requested_height) {
    // A shrunken window no longer has the corner it was placed at; center it on the
    // work area instead of leaving it crowded against one edge.
    result.left = work.left + (work_width - width) / 2;
    result.top = work.top + (work_height - height) / 2;
  } else {
    result.left = ClampLong(desired.left, work.left, work.right - width);
    result.top = ClampLong(desired.top, work.top, work.bottom - height);
  }
  result.right = result.left + width;
  result.bottom = result.top + height;
  return result;
}

// Returns the work area of |monitor| in physical pixels, or reports that it is unavailable.
bool GetWorkArea(HMONITOR monitor, RECT* work) {
  MONITORINFO info = {};
  info.cbSize = static_cast<DWORD>(sizeof(info));
  if (monitor == nullptr || !GetMonitorInfoW(monitor, &info)) {
    return false;
  }
  *work = info.rcWork;
  return true;
}

// Fits |rect| into the work area of |monitor| at |scale_factor|, taking at most |share| of
// it. A rectangle that already fits stays as it is; when the monitor's work area cannot be
// read the rectangle is left untouched.
RECT FitToMonitorWorkArea(const RECT& rect, HMONITOR monitor, double scale_factor,
                          double share) {
  RECT work = {};
  if (!GetWorkArea(monitor, &work)) {
    return rect;
  }
  return FitWindowRect(rect, work,
                       static_cast<LONG>(kMinWindowWidth * scale_factor),
                       static_cast<LONG>(kMinWindowHeight * scale_factor),
                       static_cast<LONG>(kWorkAreaMargin * scale_factor), share);
}

// Bounding rectangle of every monitor's work area. A window crossing between monitors
// during a move may straddle them, so it only has to stay inside this rectangle rather than
// inside one monitor's work area.
struct DesktopWorkBounds {
  RECT rect = {};
  bool found = false;
};

BOOL CALLBACK ExpandDesktopWorkBounds(HMONITOR monitor,
                                       HDC,
                                       LPRECT,
                                       LPARAM data) {
  MONITORINFO info = {};
  info.cbSize = static_cast<DWORD>(sizeof(info));
  if (!GetMonitorInfoW(monitor, &info)) {
    return TRUE;
  }
  auto* bounds = reinterpret_cast<DesktopWorkBounds*>(data);
  if (!bounds->found) {
    bounds->rect = info.rcWork;
    bounds->found = true;
    return TRUE;
  }
  if (info.rcWork.left < bounds->rect.left) {
    bounds->rect.left = info.rcWork.left;
  }
  if (info.rcWork.top < bounds->rect.top) {
    bounds->rect.top = info.rcWork.top;
  }
  if (info.rcWork.right > bounds->rect.right) {
    bounds->rect.right = info.rcWork.right;
  }
  if (info.rcWork.bottom > bounds->rect.bottom) {
    bounds->rect.bottom = info.rcWork.bottom;
  }
  return TRUE;
}

// Fills |bounds| with the bounding rectangle of all monitor work areas in physical pixels.
// Returns false when the monitors cannot be enumerated.
bool GetDesktopWorkBounds(RECT* bounds) {
  DesktopWorkBounds desktop;
  if (!EnumDisplayMonitors(nullptr, nullptr, ExpandDesktopWorkBounds,
                           reinterpret_cast<LPARAM>(&desktop)) ||
      !desktop.found) {
    return false;
  }
  *bounds = desktop.rect;
  return true;
}

// Dynamically loads the |EnableNonClientDpiScaling| from the User32 module.
// This API is only needed for PerMonitor V1 awareness mode.
void EnableFullDpiSupportIfAvailable(HWND hwnd) {
  HMODULE user32_module = LoadLibraryA("User32.dll");
  if (!user32_module) {
    return;
  }
  auto enable_non_client_dpi_scaling =
      reinterpret_cast<EnableNonClientDpiScaling*>(
          GetProcAddress(user32_module, "EnableNonClientDpiScaling"));
  if (enable_non_client_dpi_scaling != nullptr) {
    enable_non_client_dpi_scaling(hwnd);
  }
  FreeLibrary(user32_module);
}

}  // namespace

// Manages the Win32Window's window class registration.
class WindowClassRegistrar {
 public:
  ~WindowClassRegistrar() = default;

  // Returns the singleton registrar instance.
  static WindowClassRegistrar* GetInstance() {
    if (!instance_) {
      instance_ = new WindowClassRegistrar();
    }
    return instance_;
  }

  // Returns the name of the window class, registering the class if it hasn't
  // previously been registered.
  const wchar_t* GetWindowClass();

  // Unregisters the window class. Should only be called if there are no
  // instances of the window.
  void UnregisterWindowClass();

 private:
  WindowClassRegistrar() = default;

  static WindowClassRegistrar* instance_;

  bool class_registered_ = false;
};

WindowClassRegistrar* WindowClassRegistrar::instance_ = nullptr;

const wchar_t* WindowClassRegistrar::GetWindowClass() {
  if (!class_registered_) {
    WNDCLASS window_class{};
    window_class.hCursor = LoadCursor(nullptr, IDC_ARROW);
    window_class.lpszClassName = kWindowClassName;
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.cbClsExtra = 0;
    window_class.cbWndExtra = 0;
    window_class.hInstance = GetModuleHandle(nullptr);
    window_class.hIcon =
        LoadIcon(window_class.hInstance, MAKEINTRESOURCE(IDI_APP_ICON));
    window_class.hbrBackground = 0;
    window_class.lpszMenuName = nullptr;
    window_class.lpfnWndProc = Win32Window::WndProc;
    RegisterClass(&window_class);
    class_registered_ = true;
  }
  return kWindowClassName;
}

void WindowClassRegistrar::UnregisterWindowClass() {
  UnregisterClass(kWindowClassName, nullptr);
  class_registered_ = false;
}

Win32Window::Win32Window() {
  ++g_active_window_count;
}

Win32Window::~Win32Window() {
  --g_active_window_count;
  Destroy();
}

bool Win32Window::Create(const std::wstring& title,
                         const Point& origin,
                         const Size& size) {
  Destroy();

  const wchar_t* window_class =
      WindowClassRegistrar::GetInstance()->GetWindowClass();

  const POINT target_point = {static_cast<LONG>(origin.x),
                              static_cast<LONG>(origin.y)};
  HMONITOR monitor = MonitorFromPoint(target_point, MONITOR_DEFAULTTONEAREST);
  UINT dpi = FlutterDesktopGetDpiForMonitor(monitor);
  double scale_factor = dpi / 96.0;

  // The requested origin and size are logical pixels, scaled for the monitor's DPI. On a
  // 1080p display at 125% or 150% that makes the window wider than the screen, so fit the
  // scaled rectangle into the monitor's work area before creating the window: its title
  // bar, close button and bottom edge stay reachable, while a display with room to spare
  // opens the window exactly where it always has.
  RECT desired = {};
  desired.left = static_cast<LONG>(Scale(origin.x, scale_factor));
  desired.top = static_cast<LONG>(Scale(origin.y, scale_factor));
  desired.right = desired.left + static_cast<LONG>(Scale(size.width, scale_factor));
  desired.bottom = desired.top + static_cast<LONG>(Scale(size.height, scale_factor));
  desired = FitToMonitorWorkArea(desired, monitor, scale_factor,
                                 kMaxWorkAreaShare);

  HWND window = CreateWindow(
      window_class, title.c_str(), WS_OVERLAPPEDWINDOW,
      desired.left, desired.top, desired.right - desired.left,
      desired.bottom - desired.top,
      nullptr, nullptr, GetModuleHandle(nullptr), this);

  if (!window) {
    return false;
  }

  UpdateTheme(window);

  return OnCreate();
}

bool Win32Window::Show() {
  return ShowWindow(window_handle_, SW_SHOWNORMAL);
}

// static
LRESULT CALLBACK Win32Window::WndProc(HWND const window,
                                      UINT const message,
                                      WPARAM const wparam,
                                      LPARAM const lparam) noexcept {
  if (message == WM_NCCREATE) {
    auto window_struct = reinterpret_cast<CREATESTRUCT*>(lparam);
    SetWindowLongPtr(window, GWLP_USERDATA,
                     reinterpret_cast<LONG_PTR>(window_struct->lpCreateParams));

    auto that = static_cast<Win32Window*>(window_struct->lpCreateParams);
    EnableFullDpiSupportIfAvailable(window);
    that->window_handle_ = window;
  } else if (Win32Window* that = GetThisFromHandle(window)) {
    return that->MessageHandler(window, message, wparam, lparam);
  }

  return DefWindowProc(window, message, wparam, lparam);
}

LRESULT
Win32Window::MessageHandler(HWND hwnd,
                            UINT const message,
                            WPARAM const wparam,
                            LPARAM const lparam) noexcept {
  switch (message) {
    case WM_DESTROY:
      window_handle_ = nullptr;
      Destroy();
      if (quit_on_close_) {
        PostQuitMessage(0);
      }
      return 0;

    case WM_DPICHANGED: {
      const RECT* suggested = reinterpret_cast<const RECT*>(lparam);
      if (suggested == nullptr) {
        return 0;
      }
      // The suggested rectangle is sized for the new DPI and can be too big for the
      // monitor the window is moving to, or hang off the desktop. Cap its size like the
      // initial window, and slide it inside the work areas of every monitor when it hangs
      // off them: a window being dragged between monitors may straddle them, so it must
      // not be pulled into one of them.
      RECT target = *suggested;
      HMONITOR monitor = MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST);
      MONITORINFO monitor_info = {};
      monitor_info.cbSize = static_cast<DWORD>(sizeof(monitor_info));
      const bool have_work =
          monitor != nullptr && GetMonitorInfoW(monitor, &monitor_info);
      if (have_work) {
        const double scale_factor =
            FlutterDesktopGetDpiForMonitor(monitor) / 96.0;
        const LONG work_width =
            monitor_info.rcWork.right - monitor_info.rcWork.left;
        const LONG work_height =
            monitor_info.rcWork.bottom - monitor_info.rcWork.top;
        const LONG width = FitWorkAreaDimension(
            target.right - target.left, work_width,
            static_cast<LONG>(kMinWindowWidth * scale_factor), kMaxWorkAreaShare);
        const LONG height = FitWorkAreaDimension(
            target.bottom - target.top, work_height,
            static_cast<LONG>(kMinWindowHeight * scale_factor), kMaxWorkAreaShare);
        target.right = target.left + width;
        target.bottom = target.top + height;
      }
      RECT bounds = {};
      if (!GetDesktopWorkBounds(&bounds)) {
        if (!have_work) {
          SetWindowPos(hwnd, nullptr, target.left, target.top,
                       target.right - target.left, target.bottom - target.top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
          return 0;
        }
        bounds = monitor_info.rcWork;
      }
      const LONG width = target.right - target.left;
      const LONG height = target.bottom - target.top;
      target.left = ClampLong(target.left, bounds.left, bounds.right - width);
      target.top = ClampLong(target.top, bounds.top, bounds.bottom - height);
      SetWindowPos(hwnd, nullptr, target.left, target.top, width, height,
                   SWP_NOZORDER | SWP_NOACTIVATE);

      return 0;
    }
    case WM_SIZE: {
      RECT rect = GetClientArea();
      if (child_content_ != nullptr) {
        // Size and position the child window.
        MoveWindow(child_content_, rect.left, rect.top, rect.right - rect.left,
                   rect.bottom - rect.top, TRUE);
      }
      return 0;
    }

    case WM_ACTIVATE:
      if (child_content_ != nullptr) {
        SetFocus(child_content_);
      }
      return 0;

    case WM_DWMCOLORIZATIONCOLORCHANGED:
      UpdateTheme(hwnd);
      return 0;
  }

  return DefWindowProc(window_handle_, message, wparam, lparam);
}

void Win32Window::Destroy() {
  OnDestroy();

  if (window_handle_) {
    DestroyWindow(window_handle_);
    window_handle_ = nullptr;
  }
  if (g_active_window_count == 0) {
    WindowClassRegistrar::GetInstance()->UnregisterWindowClass();
  }
}

Win32Window* Win32Window::GetThisFromHandle(HWND const window) noexcept {
  return reinterpret_cast<Win32Window*>(
      GetWindowLongPtr(window, GWLP_USERDATA));
}

void Win32Window::SetChildContent(HWND content) {
  child_content_ = content;
  SetParent(content, window_handle_);
  RECT frame = GetClientArea();

  MoveWindow(content, frame.left, frame.top, frame.right - frame.left,
             frame.bottom - frame.top, true);

  SetFocus(child_content_);
}

RECT Win32Window::GetClientArea() {
  RECT frame;
  GetClientRect(window_handle_, &frame);
  return frame;
}

void Win32Window::SetContentSize(unsigned int width, unsigned int height) {
  if (window_handle_ == nullptr || width == 0 || height == 0) {
    return;
  }
  const double scale_factor =
      FlutterDesktopGetDpiForHWND(window_handle_) / 96.0;
  const LONG client_width = static_cast<LONG>(width * scale_factor + 0.5);
  const LONG client_height = static_cast<LONG>(height * scale_factor + 0.5);

  // Measure the frame around the client area from the window itself: its thickness
  // follows the window's DPI and style and sits outside the content asked for.
  RECT window_rect = {};
  RECT client_rect = {};
  if (!GetWindowRect(window_handle_, &window_rect) ||
      !GetClientRect(window_handle_, &client_rect)) {
    return;
  }
  const LONG frame_width = (window_rect.right - window_rect.left) -
                           (client_rect.right - client_rect.left);
  const LONG frame_height = (window_rect.bottom - window_rect.top) -
                            (client_rect.bottom - client_rect.top);
  RECT desired = {window_rect.left, window_rect.top,
                  window_rect.left + client_width + frame_width,
                  window_rect.top + client_height + frame_height};
  if (desired.right <= desired.left || desired.bottom <= desired.top) {
    return;
  }

  HMONITOR monitor = MonitorFromWindow(window_handle_, MONITOR_DEFAULTTONEAREST);
  // The requested content size is honored in full while it fits the work area; only an
  // oversized request is capped, and then at the work area itself.
  desired = FitToMonitorWorkArea(desired, monitor, scale_factor, 1.0);
  SetWindowPos(window_handle_, nullptr, desired.left, desired.top,
               desired.right - desired.left, desired.bottom - desired.top,
               SWP_NOZORDER | SWP_NOACTIVATE);
}

HWND Win32Window::GetHandle() {
  return window_handle_;
}

void Win32Window::SetQuitOnClose(bool quit_on_close) {
  quit_on_close_ = quit_on_close;
}

bool Win32Window::OnCreate() {
  // No-op; provided for subclasses.
  return true;
}

void Win32Window::OnDestroy() {
  // No-op; provided for subclasses.
}

void Win32Window::UpdateTheme(HWND const window) {
  DWORD light_mode;
  DWORD light_mode_size = sizeof(light_mode);
  LSTATUS result = RegGetValue(HKEY_CURRENT_USER, kGetPreferredBrightnessRegKey,
                               kGetPreferredBrightnessRegValue,
                               RRF_RT_REG_DWORD, nullptr, &light_mode,
                               &light_mode_size);

  if (result == ERROR_SUCCESS) {
    BOOL enable_dark_mode = light_mode == 0;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE,
                          &enable_dark_mode, sizeof(enable_dark_mode));
  }
}
