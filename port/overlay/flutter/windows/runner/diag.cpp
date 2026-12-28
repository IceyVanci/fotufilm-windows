#include "diag.h"

#if FOTUFILM_DIAGNOSTICS

#include <windows.h>
#include <winver.h>

#include <io.h>
#include <share.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

namespace {

// Where FOTUFILM_DIAG_DIR puts the log instead, and FOTUFILM_DIAG=0 turns it off for one run.
constexpr wchar_t kDirectoryVariable[] = L"FOTUFILM_DIAG_DIR";
constexpr wchar_t kDisableVariable[] = L"FOTUFILM_DIAG";
constexpr unsigned long long kFileLimitBytes = 10ull * 1024 * 1024;
constexpr unsigned long long kKeepDays = 5;

FILE* g_log = nullptr;
std::wstring g_path;
bool g_started = false;

std::wstring ExePath() {
  wchar_t buffer[MAX_PATH * 2] = {0};
  const DWORD length = ::GetModuleFileNameW(
      nullptr, buffer, static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])));
  return std::wstring(buffer, static_cast<size_t>(length));
}

std::string Utf8(const std::wstring& text) {
  if (text.empty()) {
    return std::string();
  }
  const int size = ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                        nullptr, 0, nullptr, nullptr);
  if (size <= 0) {
    return std::string();
  }
  std::string out(static_cast<size_t>(size), '\0');
  ::WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
  return out;
}

std::wstring Environment(const wchar_t* name) {
  // GetEnvironmentVariableW returns the size the value needs (including its NUL) when the
  // buffer is too small, so measure first and read into a buffer that fits. A missing value
  // and an empty one both return 0 from the measuring call, which reads as an empty string.
  DWORD size = ::GetEnvironmentVariableW(name, nullptr, 0);
  for (int attempt = 0; attempt < 4 && size > 0; ++attempt) {
    std::wstring value(static_cast<size_t>(size), L'\0');
    const DWORD written = ::GetEnvironmentVariableW(name, value.data(), size);
    if (written == 0) {
      return std::wstring();
    }
    if (written < size) {
      value.resize(static_cast<size_t>(written));
      return value;
    }
    // The value grew between the calls; the new required size came back instead.
    size = written;
  }
  return std::wstring();
}

// The version the executable's own resource states, so the log names the build it came from.
std::wstring ExeVersion() {
  const std::wstring path = ExePath();
  DWORD handle = 0;
  const DWORD size = ::GetFileVersionInfoSizeW(path.c_str(), &handle);
  if (size == 0) {
    return std::wstring();
  }
  std::wstring text(static_cast<size_t>(size), L'\0');
  if (!::GetFileVersionInfoW(path.c_str(), 0, size, text.data())) {
    return std::wstring();
  }
  struct Translation {
    WORD language;
    WORD code_page;
  };
  Translation* translation = nullptr;
  UINT length = 0;
  if (!::VerQueryValueW(text.data(), L"\\VarFileInfo\\Translation",
                        reinterpret_cast<void**>(&translation), &length) ||
      length < sizeof(Translation)) {
    return std::wstring();
  }
  wchar_t key[128] = {0};
  ::swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileVersion", translation[0].language,
               translation[0].code_page);
  wchar_t* value = nullptr;
  UINT value_length = 0;
  if (!::VerQueryValueW(text.data(), key, reinterpret_cast<void**>(&value), &value_length) ||
      value_length == 0) {
    return std::wstring();
  }
  return std::wstring(value, static_cast<size_t>(value_length) - 1);
}

std::wstring Directory() {
  const std::wstring configured = Environment(kDirectoryVariable);
  if (!configured.empty()) {
    return configured;
  }
  const std::wstring local = Environment(L"LOCALAPPDATA");
  if (local.empty()) {
    return std::wstring();
  }
  return local + L"\\Fotufilm\\logs";
}

// Appends one path component, adding a separator only when the directory does not already end
// in one, so FOTUFILM_DIAG_DIR=C:\logs\ does not produce C:\logs\\fotufilm-....log.
std::wstring Join(const std::wstring& directory, const wchar_t* name) {
  if (directory.empty()) {
    return name;
  }
  const wchar_t last = directory.back();
  if (last == L'\\' || last == L'/') {
    return directory + name;
  }
  return directory + L"\\" + name;
}

// Creates every directory in the chain, not only the last one: a fresh profile may have no
// %LOCALAPPDATA%\\Fotufilm yet. Drive and UNC roots already exist and are left alone; a
// directory that is already there is not an error either.
void MakeDirectories(const std::wstring& directory) {
  if (directory.empty()) {
    return;
  }
  size_t position = 0;
  if (directory.size() >= 2 && directory[1] == L':') {
    position = 2;  // Past "C:"; the root before the first separator already exists.
  } else if (directory.size() >= 2 && directory[0] == L'\\' && directory[1] == L'\\') {
    // A UNC root is \\server\share; the share itself cannot be created here.
    position = directory.find_first_of(L"\\/", 2);
    if (position == std::wstring::npos) {
      return;
    }
    position = directory.find_first_of(L"\\/", position + 1);
    if (position == std::wstring::npos) {
      return;
    }
  }
  for (;;) {
    const size_t separator = directory.find_first_of(L"\\/", position + 1);
    if (separator == std::wstring::npos) {
      break;
    }
    ::CreateDirectoryW(directory.substr(0, separator).c_str(), nullptr);
    position = separator;
  }
  ::CreateDirectoryW(directory.c_str(), nullptr);
}

void Line(const char* text) {
  if (g_log == nullptr) {
    return;
  }
  std::fputs(text, g_log);
  std::fputc('\n', g_log);
  std::fflush(g_log);
}

void Format(char* out, size_t size, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(out, size, format, arguments);
  va_end(arguments);
}

unsigned long long Age(const FILETIME& stamp) {
  ULARGE_INTEGER value;
  value.LowPart = stamp.dwLowDateTime;
  value.HighPart = stamp.dwHighDateTime;
  return value.QuadPart;
}

unsigned long long Now() {
  FILETIME stamp;
  ::GetSystemTimeAsFileTime(&stamp);
  return Age(stamp);
}

// Logs older than the kept window go, so a folder left for months does not grow without bound.
// Both a day's log and the one it rotated to (fotufilm-<date>.log.1) are considered.
void PrunePattern(const std::wstring& directory, const wchar_t* pattern,
                  unsigned long long window, unsigned long long now) {
  WIN32_FIND_DATAW found = {0};
  const std::wstring search_path = Join(directory, pattern);
  HANDLE search = ::FindFirstFileW(search_path.c_str(), &found);
  if (search == INVALID_HANDLE_VALUE) {
    return;
  }
  do {
    if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      continue;
    }
    if (now > Age(found.ftLastWriteTime) + window) {
      const std::wstring full = Join(directory, found.cFileName);
      ::DeleteFileW(full.c_str());
    }
  } while (::FindNextFileW(search, &found) != 0);
  ::FindClose(search);
}

void Prune(const std::wstring& directory) {
  const unsigned long long window = kKeepDays * 24ull * 60ull * 60ull * 10000000ull;
  const unsigned long long now = Now();
  PrunePattern(directory, L"fotufilm-*.log", window, now);
  PrunePattern(directory, L"fotufilm-*.log.1", window, now);
}

// A day's log past the size limit starts again as <name>.1, replacing the one before it.
void Rotate(const std::wstring& path) {
  WIN32_FILE_ATTRIBUTE_DATA data = {0};
  if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
    return;
  }
  const unsigned long long size =
      (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
  if (size < kFileLimitBytes) {
    return;
  }
  const std::wstring previous = path + L".1";
  ::DeleteFileW(previous.c_str());
  ::MoveFileW(path.c_str(), previous.c_str());
}

void Header() {
  SYSTEMTIME now = {0};
  ::GetLocalTime(&now);
  char buffer[2048];
  Format(buffer, sizeof(buffer), "=== fotufilm diagnostics: %04u-%02u-%02u %02u:%02u:%02u ===",
         now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
  Line(buffer);
  Format(buffer, sizeof(buffer), "exe        : %s", Utf8(ExePath()).c_str());
  Line(buffer);
  const std::wstring version = ExeVersion();
  Format(buffer, sizeof(buffer), "version    : %s", Utf8(version).c_str());
  Line(buffer);
  Format(buffer, sizeof(buffer), "log        : %s", Utf8(g_path).c_str());
  Line(buffer);
  OSVERSIONINFOW os_version = {0};
  os_version.dwOSVersionInfoSize = sizeof(os_version);
  using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
  const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll");
  const auto rtl_get_version =
      ntdll != nullptr ? reinterpret_cast<RtlGetVersion>(::GetProcAddress(ntdll, "RtlGetVersion"))
                       : nullptr;
  if (rtl_get_version != nullptr && rtl_get_version(&os_version) == 0) {
    Format(buffer, sizeof(buffer), "windows    : %lu.%lu build %lu", os_version.dwMajorVersion,
           os_version.dwMinorVersion, os_version.dwBuildNumber);
    Line(buffer);
  }
  Format(buffer, sizeof(buffer), "cpu avx2   : %s",
         ::IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE) != 0 ? "yes" : "no");
  Line(buffer);
  const HMODULE vulkan = ::LoadLibraryW(L"vulkan-1.dll");
  Format(buffer, sizeof(buffer), "vulkan-1   : %s", vulkan != nullptr ? "present" : "absent");
  Line(buffer);
  if (vulkan != nullptr) {
    ::FreeLibrary(vulkan);
  }
  Format(buffer, sizeof(buffer), "command    : %s", Utf8(::GetCommandLineW()).c_str());
  Line(buffer);
  const wchar_t* switches[] = {L"FOTUFILM_HOST_TIMINGS", L"FOTUFILM_TRACE_VARIANT",
                               L"FOTUFILM_VARIANT_RANK",  L"FOTUFILM_GPU_DEVICE",
                               L"FOTUFILM_NO_VULKAN",     L"FOTUFILM_HALIDE_PROFILE",
                               L"FOTUFILM_RAW_WORKING_EDGE", L"FOTUFILM_PROFILE_TRACE",
                               L"FOTUFILM_DRIVER_DIR",    L"FOTUFILM_DIAG_DIR"};
  for (const wchar_t* name : switches) {
    const std::wstring value = Environment(name);
    if (!value.empty()) {
      Format(buffer, sizeof(buffer), "env        : %ls=%ls", name, value.c_str());
      Line(buffer);
    }
  }
  Line("=== output follows ===");
}

void FlushAtExit() { diag::Shutdown(); }

}  // namespace

namespace diag {

void Start() {
  if (g_started) {
    return;
  }
  g_started = true;
  if (Environment(kDisableVariable) == L"0") {
    return;
  }
  const std::wstring directory = Directory();
  if (directory.empty()) {
    return;
  }
  MakeDirectories(directory);
  Prune(directory);
  SYSTEMTIME now = {0};
  ::GetLocalTime(&now);
  wchar_t name[64] = {0};
  ::swprintf_s(name, L"fotufilm-%04u-%02u-%02u.log", now.wYear, now.wMonth, now.wDay);
  const std::wstring path = Join(directory, name);
  Rotate(path);
  FILE* file = _wfsopen(path.c_str(), L"a", _SH_DENYNO);
  if (file == nullptr) {
    return;
  }
  // Everything the process prints goes to the file: the Swift engine, Flutter and the codecs all
  // write through the same C runtime's descriptors.
  _dup2(_fileno(file), 1);
  _dup2(_fileno(file), 2);
  ::SetStdHandle(STD_OUTPUT_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(1)));
  ::SetStdHandle(STD_ERROR_HANDLE, reinterpret_cast<HANDLE>(_get_osfhandle(2)));
  std::setvbuf(file, nullptr, _IOLBF, 16384);
  g_log = file;
  g_path = path;
  std::atexit(FlushAtExit);
  Header();
}

void Shutdown() {
  if (g_log == nullptr) {
    return;
  }
  std::fflush(g_log);
  std::fclose(g_log);
  g_log = nullptr;
}

void Note(const char* text) {
  if (text != nullptr) {
    Line(text);
  }
}

void NoteWide(const wchar_t* text) {
  if (text != nullptr) {
    Line(Utf8(text).c_str());
  }
}

bool Enabled() { return g_log != nullptr; }

}  // namespace diag

#else

namespace diag {

void Start() {}
void Shutdown() {}
void Note(const char*) {}
void NoteWide(const wchar_t*) {}
bool Enabled() { return false; }

}  // namespace diag

#endif  // FOTUFILM_DIAGNOSTICS
