// Experimental Win32 HLE surface for Project Eagle v1.3 ($fastman92limitAdjuster, PECore, CLEO4/5 hybrid, ModLoader, Lua HUD).
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "guest.h"
#include "win32.h"

namespace gta {
namespace {

std::string w2u(Runtime& rt, uint32_t a) {
  std::string s;
  if (!a) return s;
  for (uint32_t c; (c = rt.g.at<uint16_t>(a)) != 0; a += 2) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xc0 | (c >> 6)); s += char(0x80 | (c & 0x3f)); }
    else { s += char(0xe0 | (c >> 12)); s += char(0x80 | ((c >> 6) & 0x3f)); s += char(0x80 | (c & 0x3f)); }
  }
  return s;
}

uint32_t u2w(Runtime& rt, uint32_t dst, uint32_t cap, const std::string& s) {
  uint32_t n = 0;
  for (size_t i = 0; i < s.size() && n + 1 < cap; i++) rt.g.at<uint16_t>(dst + 2 * n++) = uint8_t(s[i]);
  if (cap) rt.g.at<uint16_t>(dst + 2 * n) = 0;
  return n;
}

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
  return s.substr(a, b - a);
}

// Simple INI reader/writer for GetPrivateProfile* / WritePrivateProfile*.
struct IniData {
  std::vector<std::string> sec_order;
  std::map<std::string, std::string> sec_orig;
  std::map<std::string, std::vector<std::pair<std::string, std::string>>> kv;
};

IniData parse_ini(const std::string& host_path) {
  IniData d;
  std::ifstream in(host_path);
  if (!in) return d;
  std::string cur;
  std::string line;
  while (std::getline(in, line)) {
    std::string t = trim(line);
    if (t.empty() || t[0] == ';' || t[0] == '#') continue;
    if (t.front() == '[' && t.back() == ']') {
      std::string orig = trim(t.substr(1, t.size() - 2));
      cur = lower(orig);
      if (!d.sec_orig.count(cur)) { d.sec_orig[cur] = orig; d.sec_order.push_back(cur); }
      continue;
    }
    size_t eq = t.find('=');
    if (eq == std::string::npos) continue;
    std::string k = trim(t.substr(0, eq));
    std::string v = trim(t.substr(eq + 1));
    // strip surrounding quotes per Win32 GetPrivateProfileString
    if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\'')))
      v = v.substr(1, v.size() - 2);
    d.kv[cur].push_back({k, v});
  }
  return d;
}

std::string resolve_ini_path(Runtime& rt, const std::string& fn, bool for_write = false) {
  if (fn.empty()) return "";
  if (for_write) return rt.vfs.resolve_write(fn, false);
  std::string h = rt.vfs.resolve_read(fn);
  if (!h.empty()) return h;
  return rt.vfs.resolve_read(std::string(Vfs::kRoot) + "\\" + fn);
}

struct FileMappingInfo {
  int fd = -1;
  uint64_t size = 0;
  std::string name;
};
std::map<uint32_t, FileMappingInfo>& mappings() { static std::map<uint32_t, FileMappingInfo> m; return m; }
std::map<uint32_t, uint32_t>& mapped_views() { static std::map<uint32_t, uint32_t> m; return m; }
std::map<std::string, std::string>& guest_env() { static std::map<std::string, std::string> m; return m; }

}  // namespace

// ---- File Mapping (used by gta_pe.exe, modloader.asi) ----
API("kernel32", CreateFileMappingA, 6) {
  uint32_t hFile = rt.arg(0), maxHi = rt.arg(3), maxLo = rt.arg(4), namePtr = rt.arg(5);
  int dup_fd = -1;
  uint64_t sz = (uint64_t(maxHi) << 32) | maxLo;
  if (hFile != 0xffffffffu && hFile != 0) {
    KObj* fo = w32().get(hFile);
    if (!fo || fo->fd < 0) { set_err(rt, 6); return 0; }
    dup_fd = dup(fo->fd);
    struct stat st{};
    if (!sz && fstat(dup_fd, &st) == 0) sz = uint64_t(st.st_size);
  }
  KObj o; o.type = KObj::Mapping; o.fd = dup_fd;
  uint32_t h = w32().new_handle(o);
  mappings()[h] = FileMappingInfo{dup_fd, sz, namePtr ? rt.str(namePtr) : ""};
  return h;
});

API("kernel32", OpenFileMappingA, 3) {
  std::string name = rt.str(rt.arg(2));
  for (auto& [h, info] : mappings()) {
    if (!name.empty() && info.name == name) return h;
  }
  set_err(rt, 2);
  return 0;
});

API("kernel32", MapViewOfFile, 5) {
  uint32_t hMap = rt.arg(0), offHi = rt.arg(2), offLo = rt.arg(3), nbytes = rt.arg(4);
  auto it = mappings().find(hMap);
  if (it == mappings().end()) { set_err(rt, 6); return 0; }
  uint64_t off = (uint64_t(offHi) << 32) | offLo;
  uint64_t len = nbytes ? uint64_t(nbytes) : (it->second.size > off ? it->second.size - off : 0);
  if (!len) len = 4096;
  uint32_t addr = rt.g.virtual_alloc(0, uint32_t(len));
  if (!addr) { set_err(rt, 8); return 0; }
  if (it->second.fd >= 0) {
    ssize_t r = pread(it->second.fd, rt.g.ptr(addr), size_t(len), off_t(off));
    (void)r;
  }
  mapped_views()[addr] = uint32_t(len);
  return addr;
});

API("kernel32", UnmapViewOfFile, 1) {
  mapped_views().erase(rt.arg(0));
  return 1;
});

// ---- Private Profile (INI) APIs (used by Fastman92 Limit Adjuster, CLEO 5) ----
API("kernel32", GetPrivateProfileStringA, 6) {
  uint32_t appP = rt.arg(0), keyP = rt.arg(1), defP = rt.arg(2), outP = rt.arg(3), sz = rt.arg(4), fnP = rt.arg(5);
  if (!outP || !sz) return 0;
  std::string fn = rt.str(fnP);
  std::string host = resolve_ini_path(rt, fn);
  IniData ini = host.empty() ? IniData{} : parse_ini(host);
  char* out = reinterpret_cast<char*>(rt.g.ptr(outP));
  if (!appP) {   // enumerate section names (double-null terminated)
    uint32_t pos = 0;
    for (auto& sec : ini.sec_order) {
      const std::string& orig = ini.sec_orig[sec];
      if (pos + orig.size() + 2 > sz) break;
      memcpy(out + pos, orig.c_str(), orig.size() + 1);
      pos += uint32_t(orig.size() + 1);
    }
    if (pos < sz) out[pos] = 0;
    if (pos + 1 < sz) out[pos + 1] = 0;
    return pos > 0 ? pos - 1 : 0;
  }
  std::string sec = lower(rt.str(appP));
  if (!keyP) {   // enumerate keys in section
    uint32_t pos = 0;
    auto it = ini.kv.find(sec);
    if (it != ini.kv.end()) {
      for (auto& [k, _] : it->second) {
        if (pos + k.size() + 2 > sz) break;
        memcpy(out + pos, k.c_str(), k.size() + 1);
        pos += uint32_t(k.size() + 1);
      }
    }
    if (pos < sz) out[pos] = 0;
    if (pos + 1 < sz) out[pos + 1] = 0;
    return pos > 0 ? pos - 1 : 0;
  }
  std::string key = lower(rt.str(keyP));
  std::string val = defP ? rt.str(defP) : "";
  auto it = ini.kv.find(sec);
  if (it != ini.kv.end()) {
    for (auto& [k, v] : it->second) {
      if (lower(k) == key) { val = v; break; }
    }
  }
  uint32_t n = std::min<uint32_t>(uint32_t(val.size()), sz - 1);
  memcpy(out, val.data(), n);
  out[n] = 0;
  return n;
});

API("kernel32", GetPrivateProfileIntA, 4) {
  std::string sec = lower(rt.str(rt.arg(0))), key = lower(rt.str(rt.arg(1))), fn = rt.str(rt.arg(3));
  uint32_t def = rt.arg(2);
  std::string host = resolve_ini_path(rt, fn);
  if (host.empty()) return def;
  IniData ini = parse_ini(host);
  auto it = ini.kv.find(sec);
  if (it != ini.kv.end()) {
    for (auto& [k, v] : it->second) {
      if (lower(k) == key) return uint32_t(strtol(v.c_str(), nullptr, 0));
    }
  }
  return def;
});

API("kernel32", GetPrivateProfileSectionNamesA, 3) {
  uint32_t outP = rt.arg(0), sz = rt.arg(1);
  std::string host = resolve_ini_path(rt, rt.str(rt.arg(2)));
  if (!outP || !sz) return 0;
  char* out = reinterpret_cast<char*>(rt.g.ptr(outP));
  IniData ini = host.empty() ? IniData{} : parse_ini(host);
  uint32_t pos = 0;
  for (auto& sec : ini.sec_order) {
    const std::string& orig = ini.sec_orig[sec];
    if (pos + orig.size() + 2 > sz) break;
    memcpy(out + pos, orig.c_str(), orig.size() + 1);
    pos += uint32_t(orig.size() + 1);
  }
  if (pos < sz) out[pos] = 0;
  if (pos + 1 < sz) out[pos + 1] = 0;
  return pos > 0 ? pos - 1 : 0;
});

API("kernel32", WritePrivateProfileStringA, 4) {
  std::string sec = rt.str(rt.arg(0)), key = rt.str(rt.arg(1)), val = rt.str(rt.arg(2)), fn = rt.str(rt.arg(3));
  std::string host = resolve_ini_path(rt, fn, true);
  if (host.empty()) return 0;
  IniData ini = parse_ini(host);
  std::string lsec = lower(sec), lkey = lower(key);
  if (!ini.sec_orig.count(lsec)) { ini.sec_orig[lsec] = sec; ini.sec_order.push_back(lsec); }
  bool replaced = false;
  for (auto& kv : ini.kv[lsec]) {
    if (lower(kv.first) == lkey) { kv.second = val; replaced = true; break; }
  }
  if (!replaced) ini.kv[lsec].push_back({key, val});
  std::ofstream out(host);
  if (!out) return 0;
  for (auto& s : ini.sec_order) {
    out << "[" << ini.sec_orig[s] << "]\n";
    for (auto& [k, v] : ini.kv[s]) out << k << "=" << v << "\n";
  }
  return 1;
});

// ---- Time / Environment / Paths / System ----
API("kernel32", GetSystemTime, 1) {
  time_t now = time(nullptr);
  struct tm tm{}; gmtime_r(&now, &tm);
  uint16_t v[8] = {uint16_t(tm.tm_year + 1900), uint16_t(tm.tm_mon + 1), uint16_t(tm.tm_wday), uint16_t(tm.tm_mday),
                   uint16_t(tm.tm_hour), uint16_t(tm.tm_min), uint16_t(tm.tm_sec), 0};
  memcpy(rt.g.ptr(rt.arg(0)), v, sizeof v);
  return 0;
});

API("kernel32", GetDynamicTimeZoneInformation, 1) {
  memset(rt.g.ptr(rt.arg(0)), 0, 432);
  return 0;   // TIME_ZONE_ID_UNKNOWN
});

API("kernel32", GetTempPathA, 2) {
  uint32_t sz = rt.arg(0), dst = rt.arg(1);
  const std::string p = "C:\\Temp\\";
  if (dst && sz > p.size()) memcpy(rt.g.ptr(dst), p.c_str(), p.size() + 1);
  return uint32_t(p.size());
});

API("kernel32", GetTempFileNameA, 4) {
  static uint32_t seq = 1;
  std::string dir = rt.str(rt.arg(0)), pre = rt.str(rt.arg(1));
  uint32_t unique = rt.arg(2) ? rt.arg(2) : seq++;
  char buf[260];
  snprintf(buf, sizeof buf, "%s%s%.3s%04X.tmp", dir.c_str(), (!dir.empty() && dir.back() != '\\') ? "\\" : "", pre.c_str(), unique & 0xffff);
  strcpy(reinterpret_cast<char*>(rt.g.ptr(rt.arg(3))), buf);
  return unique;
});

API("kernel32", GetComputerNameA, 2) {
  uint32_t dst = rt.arg(0), szP = rt.arg(1);
  const char* name = "SAIF-MAC";
  uint32_t len = uint32_t(strlen(name));
  if (szP && rt.g.at<uint32_t>(szP) > len) {
    memcpy(rt.g.ptr(dst), name, len + 1);
    rt.g.at<uint32_t>(szP) = len;
    return 1;
  }
  if (szP) rt.g.at<uint32_t>(szP) = len + 1;
  return 0;
});

API("kernel32", ExpandEnvironmentStringsA, 3) {
  std::string src = rt.str(rt.arg(0));
  uint32_t dst = rt.arg(1), sz = rt.arg(2);
  if (dst && sz) {
    uint32_t n = std::min<uint32_t>(uint32_t(src.size()), sz - 1);
    memcpy(rt.g.ptr(dst), src.data(), n);
    rt.g.at<uint8_t>(dst + n) = 0;
  }
  return uint32_t(src.size() + 1);
});

API("kernel32", SetEnvironmentVariableW, 2) {
  std::string k = w2u(rt, rt.arg(0));
  if (rt.arg(1)) guest_env()[lower(k)] = w2u(rt, rt.arg(1));
  else guest_env().erase(lower(k));
  return 1;
});

API("kernel32", GetDriveTypeW, 1) { return 3; });   // DRIVE_FIXED

API("kernel32", GetDateFormatW, 6) {
  uint32_t out = rt.arg(4), cap = rt.arg(5);
  std::string s = "2026-12-26";
  return out && cap ? u2w(rt, out, cap, s) + 1 : uint32_t(s.size() + 1);
});

API("kernel32", GetTimeFormatW, 6) {
  uint32_t out = rt.arg(4), cap = rt.arg(5);
  std::string s = "12:00:00";
  return out && cap ? u2w(rt, out, cap, s) + 1 : uint32_t(s.size() + 1);
});

API("kernel32", CreateFile2, 5) {
  // (lpFileName, dwDesiredAccess, dwShareMode, dwCreationDisposition, pCreateExParams) -> forward to CreateFileW logic via VFS
  std::string name = w2u(rt, rt.arg(0));
  uint32_t access = rt.arg(1), disp = rt.arg(3);
  bool write = (access & 0x40000000u) != 0;
  std::string host = write ? rt.vfs.resolve_write(name, disp == 1 || disp == 2 || disp == 4) : rt.vfs.resolve_read(name);
  if (host.empty()) { set_err(rt, 2); return 0xffffffffu; }
  int flags = write ? (O_RDWR | (disp == 2 ? O_CREAT | O_TRUNC : disp == 4 ? O_CREAT : 0)) : O_RDONLY;
  int fd = open(host.c_str(), flags, 0644);
  if (fd < 0) { set_err(rt, 2); return 0xffffffffu; }
  KObj o; o.type = KObj::File; o.fd = fd; o.path = host;
  return w32().new_handle(o);
});

// ---- PSAPI / K32 module inspection (used by Fastman92 Limit Adjuster, PECore) ----
static uint32_t do_get_module_info(Runtime& rt) {
  uint32_t hMod = rt.arg(1), infoP = rt.arg(2), cb = rt.arg(3);
  if (!infoP || cb < 12) return 0;
  if (!hMod || hMod == rt.pe.image_base) {
    rt.g.at<uint32_t>(infoP) = rt.pe.image_base;
    rt.g.at<uint32_t>(infoP + 4) = rt.pe.size_of_image;
    rt.g.at<uint32_t>(infoP + 8) = rt.pe.image_base + rt.pe.entry_rva;
    return 1;
  }
  if (GuestModule* gm = guest_module_at(hMod)) {
    rt.g.at<uint32_t>(infoP) = gm->base;
    rt.g.at<uint32_t>(infoP + 4) = gm->size;
    rt.g.at<uint32_t>(infoP + 8) = gm->entry;
    return 1;
  }
  return 0;
}
API("psapi", GetModuleInformation, 4) { return do_get_module_info(rt); });
API("kernel32", K32GetModuleInformation, 4) { return do_get_module_info(rt); });

static uint32_t do_enum_process_modules(Runtime& rt) {
  uint32_t arr = rt.arg(1), cb = rt.arg(2), needed = rt.arg(3);
  std::vector<uint32_t> mods = {rt.pe.image_base};
  for (uint32_t b : guest_module_bases()) mods.push_back(b);
  uint32_t req = uint32_t(mods.size() * 4);
  if (needed) rt.g.at<uint32_t>(needed) = req;
  uint32_t cnt = std::min<uint32_t>(uint32_t(mods.size()), cb / 4);
  for (uint32_t i = 0; i < cnt; i++) rt.g.at<uint32_t>(arr + 4 * i) = mods[i];
  return 1;
}
API("psapi", EnumProcessModules, 4) { return do_enum_process_modules(rt); });
API("kernel32", K32EnumProcessModules, 4) { return do_enum_process_modules(rt); });

API("kernel32", K32GetModuleFileNameExA, 4) {
  uint32_t hMod = rt.arg(1), outP = rt.arg(2), cap = rt.arg(3);
  std::string path = std::string(Vfs::kRoot) + "\\gta_pe.exe";
  if (GuestModule* gm = guest_module_at(hMod)) path = gm->guest_path;
  if (!outP || !cap) return 0;
  uint32_t n = std::min<uint32_t>(uint32_t(path.size()), cap - 1);
  memcpy(rt.g.ptr(outP), path.data(), n);
  rt.g.at<uint8_t>(outP + n) = 0;
  return n;
});

API("kernel32", K32GetProcessMemoryInfo, 3) {
  uint32_t p = rt.arg(1), cb = rt.arg(2);
  if (p && cb) {
    memset(rt.g.ptr(p), 0, cb);
    if (cb >= 4) rt.g.at<uint32_t>(p) = cb;
    if (cb >= 16) rt.g.at<uint32_t>(p + 12) = 256u << 20;   // WorkingSetSize ~256MB
  }
  return 1;
});

// ---- Shlwapi / Shell32 ----
API("shlwapi", PathIsRelativeA, 1) {
  std::string s = rt.str(rt.arg(0));
  if (s.size() >= 2 && std::isalpha((unsigned char)s[0]) && s[1] == ':') return 0;
  if (!s.empty() && (s[0] == '\\' || s[0] == '/')) return 0;
  return 1;
});

API("shlwapi", PathFindFileNameW, 1) {
  uint32_t a = rt.arg(0), last = a;
  for (uint32_t p = a; rt.g.at<uint16_t>(p); p += 2) {
    uint16_t c = rt.g.at<uint16_t>(p);
    if (c == '\\' || c == '/') last = p + 2;
  }
  return last;
});

API("shell32", SHCreateDirectoryExA, 3) {
  std::string host = rt.vfs.resolve_write(rt.str(rt.arg(1)), true);
  if (host.empty()) return 161;
  std::error_code ec;
  std::filesystem::create_directories(host, ec);
  return ec ? 5 : 0;
});

API("shell32", SHGetSpecialFolderPathA, 4) {
  uint32_t dst = rt.arg(1);
  int csidl = int(rt.arg(2));
  const char* dir = shell_folder_dir(csidl);
  if (!dir || !dst) return 0;
  strcpy(reinterpret_cast<char*>(rt.g.ptr(dst)), dir);
  return 1;
});

API("shell32", ShellExecuteA, 6) { return 33; });

// ---- Thread / Misc Kernel32 / Ntdll / User32 / GDI / WinMM / ComCtl / DbgHelp stubs ----
API("kernel32", GetThreadId, 1) {
  KObj* o = w32().get(rt.arg(0));
  return (o && o->thread) ? o->thread->id : (rt.cur ? rt.cur->id : 0);
});
API("kernel32", OpenThread, 3) {
  uint32_t tid = rt.arg(2);
  for (auto& t : rt.threads) {
    if (t->id == tid) { KObj o; o.type = KObj::ThreadObj; o.thread = t.get(); return w32().new_handle(o); }
  }
  return 0;
});
API("kernel32", Thread32First, 2) { return 0; });
API("kernel32", Thread32Next, 2) { return 0; });
API("kernel32", AllocConsole, 0) { return 1; });
API("kernel32", WriteConsoleA, 5) {
  uint32_t buf = rt.arg(1), n = rt.arg(2), written = rt.arg(3);
  if (buf && n) fwrite(rt.g.ptr(buf), 1, n, stderr);
  if (written) rt.g.at<uint32_t>(written) = n;
  return 1;
});
API("kernel32", GetConsoleScreenBufferInfo, 2) { memset(rt.g.ptr(rt.arg(1)), 0, 22); return 1; });
API("kernel32", SetConsoleTextAttribute, 2) { return 1; });
API("kernel32", CancelIo, 1) { return 1; });
API("kernel32", ReadDirectoryChangesW, 8) { return 0; });
API("kernel32", PeekNamedPipe, 6) { return 0; });
API("kernel32", CreatePipe, 4) { return 0; });
API("kernel32", CreateProcessW, 10) { return 0; });
API("kernel32", GetExitCodeProcess, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0; return 1; });
API("kernel32", DuplicateHandle, 7) { if (rt.arg(3)) rt.g.at<uint32_t>(rt.arg(3)) = rt.arg(1); return 1; });
API("kernel32", GetDiskFreeSpaceExW, 4) {
  uint64_t avail = 32ull << 30;
  if (rt.arg(1)) rt.g.at<uint64_t>(rt.arg(1)) = avail;
  if (rt.arg(2)) rt.g.at<uint64_t>(rt.arg(2)) = 500ull << 30;
  if (rt.arg(3)) rt.g.at<uint64_t>(rt.arg(3)) = avail;
  return 1;
});
API("kernel32", GetFinalPathNameByHandleW, 4) {
  KObj* o = w32().get(rt.arg(0));
  if (!o) return 0;
  std::string s = std::string(Vfs::kRoot) + "\\";
  return u2w(rt, rt.arg(1), rt.arg(2), s);
});
API("kernel32", SetFileTime, 4) { return 1; });
API("kernel32", CreateDirectoryExW, 3) { return 1; });
API("kernel32", CompareStringEx, 9) { return 2; });
API("kernel32", HeapValidate, 3) { return 1; });
API("kernel32", HeapQueryInformation, 5) { return 0; });
API("kernel32", SetProcessDEPPolicy, 1) { return 1; });
API("kernel32", GetCurrentPackageId, 2) { return 15700; });   // APPMODEL_ERROR_NO_PACKAGE
API("kernel32", InterlockedPushEntrySList, 2) { return 0; });

struct LdrNotif { uint32_t fn, ctx, cookie; };
static std::vector<LdrNotif>& ldr_notifs() { static std::vector<LdrNotif> v; return v; }

void ldr_notify_dll_loaded(Runtime& rt, const GuestModule& m) {
  if (ldr_notifs().empty()) return;
  // Build LDR_DLL_LOADED_NOTIFICATION_DATA (20 bytes) + two UNICODE_STRINGs (8 bytes each) + UTF-16 buffers on guest heap
  std::string full = m.guest_path;
  size_t sl = full.find_last_of("\\/");
  std::string base = sl == std::string::npos ? full : full.substr(sl + 1);
  uint32_t full_buf = rt.g.heap_alloc(uint32_t((full.size() + 1) * 2), true);
  uint32_t base_buf = rt.g.heap_alloc(uint32_t((base.size() + 1) * 2), true);
  uint32_t flen = u2w(rt, full_buf, uint32_t(full.size() + 1), full);
  uint32_t blen = u2w(rt, base_buf, uint32_t(base.size() + 1), base);
  uint32_t full_us = rt.g.heap_alloc(8, true), base_us = rt.g.heap_alloc(8, true);
  rt.g.at<uint16_t>(full_us) = uint16_t(flen * 2); rt.g.at<uint16_t>(full_us + 2) = uint16_t((flen + 1) * 2); rt.g.at<uint32_t>(full_us + 4) = full_buf;
  rt.g.at<uint16_t>(base_us) = uint16_t(blen * 2); rt.g.at<uint16_t>(base_us + 2) = uint16_t((blen + 1) * 2); rt.g.at<uint32_t>(base_us + 4) = base_buf;
  uint32_t data = rt.g.heap_alloc(20, true);
  rt.g.at<uint32_t>(data + 0) = 0;         // Flags
  rt.g.at<uint32_t>(data + 4) = full_us;   // FullDllName
  rt.g.at<uint32_t>(data + 8) = base_us;   // BaseDllName
  rt.g.at<uint32_t>(data + 12) = m.base;   // DllBase
  rt.g.at<uint32_t>(data + 16) = m.size;   // SizeOfImage
  auto copy = ldr_notifs();
  for (auto& n : copy) {
    if (rt.exiting) break;
    fprintf(stderr, "[ldr] notifying 0x%08x of loaded %s (base 0x%08x)\n", n.fn, base.c_str(), m.base);
    rt.call_guest(n.fn, {1u, data, n.ctx});   // LDR_DLL_NOTIFICATION_REASON_LOADED = 1
  }
}

API("ntdll", NtGetNextThread, 6) { return 0x8000001au; });   // STATUS_NO_MORE_ENTRIES
API("ntdll", RtlUnwind, 4) { return api_table().at("kernel32!RtlUnwind").fn(rt); });
API("ntdll", LdrRegisterDllNotification, 4) {
  static uint32_t next_cookie = 0x1e000001;
  uint32_t fn = rt.arg(1), ctx = rt.arg(2), cookie_out = rt.arg(3);
  uint32_t ck = next_cookie++;
  if (fn) ldr_notifs().push_back({fn, ctx, ck});
  if (cookie_out) rt.g.at<uint32_t>(cookie_out) = ck;
  return 0;
});
API("ntdll", LdrUnregisterDllNotification, 1) {
  uint32_t ck = rt.arg(0);
  auto& v = ldr_notifs();
  v.erase(std::remove_if(v.begin(), v.end(), [ck](const LdrNotif& n) { return n.cookie == ck; }), v.end());
  return 0;
});

API("user32", GetActiveWindow, 0) { return api_table().at("user32!GetForegroundWindow").fn(rt); });
API("user32", IsWindow, 1) { return rt.arg(0) ? 1 : 0; });
API("user32", GetCapture, 0) { return 0; });
API("user32", GetWindow, 2) { return 0; });
API("user32", SetWindowsHookExA, 4) { return 0x1c000001; });
API("user32", InvalidateRect, 3) { return 1; });
API("user32", GetDlgCtrlID, 1) { return 0; });
API("user32", LoadBitmapA, 2) { return 0x1c000002; });
API("user32", GetSysColorBrush, 1) { return 0x1c000003; });
API("user32", SendDlgItemMessageA, 5) { return 0; });
API("user32", UpdateLayeredWindow, 9) { return 1; });
API("gdi32", SetDIBits, 7) { return 0; });
API("winmm", PlaySoundA, 3) { return 1; });
static ::gta::ApiReg _reg_comctl32_17("comctl32!#17", 0, [](::gta::Runtime&) -> uint32_t { return 1; });   // InitCommonControls
API("ole32", CreateStreamOnHGlobal, 3) { return 0x80004001u; });   // E_NOTIMPL

// DbgHelp crash-handler stubs
API("dbghelp", SymInitialize, 3) { return 0; });
API("dbghelp", SymCleanup, 1) { return 1; });
API("dbghelp", SymSetOptions, 1) { return 0; });
API("dbghelp", SymFromAddr, 4) { return 0; });
API("dbghelp", SymGetLineFromAddr64, 4) { return 0; });
API("dbghelp", SymFunctionTableAccess64, 2) { return 0; });
API("dbghelp", SymGetModuleBase64, 2) { return 0; });
API("dbghelp", StackWalk64, 9) { return 0; });
API("dbghelp", MiniDumpWriteDump, 7) { return 0; });

// GDI+ Flat API stubs (PECore splash window & status banner; exact stdcall arg counts from MSDN)
API("gdiplus", GdiplusStartup, 3) { if (rt.arg(0)) rt.g.at<uint32_t>(rt.arg(0)) = 0x1d000001; return 0; });
API("gdiplus", GdiplusShutdown, 1) { return 0; });
API("gdiplus", GdipAlloc, 1) { return rt.g.heap_alloc(rt.arg(0)); });
API("gdiplus", GdipFree, 1) { rt.g.heap_free(rt.arg(0)); return 0; });
API("gdiplus", GdipCreateFromHDC, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0x1d000010; return 0; });
API("gdiplus", GdipDeleteGraphics, 1) { return 0; });
API("gdiplus", GdipCreateSolidFill, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0x1d000011; return 0; });
API("gdiplus", GdipCloneBrush, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0x1d000011; return 0; });
API("gdiplus", GdipDeleteBrush, 1) { return 0; });
API("gdiplus", GdipLoadImageFromStream, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0x1d000012; return 0; });
API("gdiplus", GdipCloneImage, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 0x1d000012; return 0; });
API("gdiplus", GdipDisposeImage, 1) { return 0; });
API("gdiplus", GdipGetImageWidth, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 640; return 0; });
API("gdiplus", GdipGetImageHeight, 2) { if (rt.arg(1)) rt.g.at<uint32_t>(rt.arg(1)) = 480; return 0; });
API("gdiplus", GdipCreateImageAttributes, 1) { if (rt.arg(0)) rt.g.at<uint32_t>(rt.arg(0)) = 0x1d000013; return 0; });
API("gdiplus", GdipDisposeImageAttributes, 1) { return 0; });
API("gdiplus", GdipSetImageAttributesColorMatrix, 6) { return 0; });
API("gdiplus", GdipSetCompositingMode, 2) { return 0; });
API("gdiplus", GdipSetCompositingQuality, 2) { return 0; });
API("gdiplus", GdipSetSmoothingMode, 2) { return 0; });
API("gdiplus", GdipSetTextRenderingHint, 2) { return 0; });
API("gdiplus", GdipDrawImageRectRectI, 14) { return 0; });
API("gdiplus", GdipCreateFontFamilyFromName, 3) { if (rt.arg(2)) rt.g.at<uint32_t>(rt.arg(2)) = 0x1d000014; return 0; });
API("gdiplus", GdipDeleteFontFamily, 1) { return 0; });
API("gdiplus", GdipCreateFont, 5) { if (rt.arg(4)) rt.g.at<uint32_t>(rt.arg(4)) = 0x1d000015; return 0; });
API("gdiplus", GdipDeleteFont, 1) { return 0; });
API("gdiplus", GdipDrawString, 7) { return 0; });
API("gdiplus", GdipCreateStringFormat, 3) { if (rt.arg(2)) rt.g.at<uint32_t>(rt.arg(2)) = 0x1d000016; return 0; });
API("gdiplus", GdipDeleteStringFormat, 1) { return 0; });
API("gdiplus", GdipSetStringFormatAlign, 2) { return 0; });
API("gdiplus", GdipSetStringFormatLineAlign, 2) { return 0; });

// ---- UCRT / VCRUNTIME140 additions redirected to msvcrt ----
API("msvcrt", _initialize_onexit_table, -1) {
  uint32_t tbl = rt.arg(0);
  if (tbl) { rt.g.at<uint32_t>(tbl) = 0; rt.g.at<uint32_t>(tbl + 4) = 0; rt.g.at<uint32_t>(tbl + 8) = 0; }
  return 0;
});
API("msvcrt", _register_onexit_function, -2) { return 0; });
API("msvcrt", _execute_onexit_table, -1) { return 0; });
API("msvcrt", _initialize_narrow_environment, -0) { return 0; });
API("msvcrt", _configure_narrow_argv, -1) { return 0; });
API("msvcrt", _cexit, -0) { return 0; });
API("msvcrt", _seh_filter_dll, -2) { return 0; });
API("msvcrt", _except_handler4_common, -6) { return 1; });   // ExceptionContinueSearch
API("msvcrt", __std_type_info_destroy_list, -1) { return 0; });
API("msvcrt", __DestructExceptionObject, -2) { return 0; });
API("msvcrt", _initterm, -2) {
  uint32_t a = rt.arg(0), b = rt.arg(1);
  for (uint32_t p = a; p < b; p += 4) {
    uint32_t fn = rt.g.at<uint32_t>(p);
    if (fn) rt.call_guest(fn, {});
  }
  return 0;
});
API("msvcrt", _initterm_e, -2) {
  uint32_t a = rt.arg(0), b = rt.arg(1);
  for (uint32_t p = a; p < b; p += 4) {
    uint32_t fn = rt.g.at<uint32_t>(p);
    if (fn) { uint32_t r = rt.call_guest(fn, {}); if (r) return r; }
  }
  return 0;
});
API("msvcrt", __acrt_iob_func, -1) {
  static uint32_t iob = 0;
  if (!iob) iob = rt.g.heap_alloc(3 * 32, true);
  uint32_t idx = rt.arg(0);
  return iob + (idx < 3 ? idx : 0) * 32;
});
API("msvcrt", __stdio_common_vsprintf, -7) {
  // (options_lo, options_hi, buf, buflen, fmt, locale, va) -> minimal safe formatter
  uint32_t dst = rt.arg(2), cap = rt.arg(3), fmtP = rt.arg(4);
  if (!dst || !cap) return 0;
  std::string f = fmtP ? rt.str(fmtP) : "";
  uint32_t n = std::min<uint32_t>(uint32_t(f.size()), cap - 1);
  memcpy(rt.g.ptr(dst), f.data(), n);
  rt.g.at<uint8_t>(dst + n) = 0;
  return n;
});
API("msvcrt", __stdio_common_vfprintf, -6) { return 0; });
API("msvcrt", __stdio_common_vsprintf_s, -7) { return api_table().at("msvcrt!__stdio_common_vsprintf").fn(rt); });
API("msvcrt", __stdio_common_vsnprintf_s, -8) { return api_table().at("msvcrt!__stdio_common_vsprintf").fn(rt); });
API("msvcrt", _open, -3) { return uint32_t(-1); });
API("msvcrt", _wopen, -3) { return uint32_t(-1); });
API("msvcrt", _read, -3) { return uint32_t(-1); });
API("msvcrt", _write, -3) { return uint32_t(-1); });
API("msvcrt", _close, -1) { return 0; });
API("msvcrt", _lseeki64, -4) { return uint32_t(-1); });
API("msvcrt", wcstombs, -3) {
  uint32_t dst = rt.arg(0), src = rt.arg(1), n = rt.arg(2);
  std::string s = w2u(rt, src);
  if (dst && n) {
    uint32_t k = std::min<uint32_t>(uint32_t(s.size()), n - 1);
    memcpy(rt.g.ptr(dst), s.data(), k);
    rt.g.at<uint8_t>(dst + k) = 0;
    return k;
  }
  return uint32_t(s.size());
});

// ---- Win7+ Threadpool & Synchronization APIs (PECore GPS std::async / MSVC ConcRT / discord-rpc) ----
namespace {
struct TpWorkObj {
  uint32_t fn = 0;
  uint32_t ctx = 0;
  int active = 0;
  bool closed = false;
};
static std::unordered_map<uint32_t, TpWorkObj> g_tp_works;
static uint32_t g_tp_next_id = 0x5c000001u;
static uint32_t g_tp_tramp = 0;

static uint32_t ensure_tp_trampoline(Runtime& rt) {
  if (g_tp_tramp) return g_tp_tramp;
  uint32_t done_thunk = rt.make_thunk("saif_pe", "TpWorkDone");
  g_tp_tramp = rt.g.virtual_alloc(0, 0x1000);
  uint8_t* p = rt.g.ptr(g_tp_tramp);
  // [esp+0]=kThreadExitThunk, [esp+4]=rec {fn, ctx, work_id, is_simple}
  uint8_t code[] = {
    0x8b, 0x44, 0x24, 0x04,       // mov eax, [esp+4]
    0x56,                         // push esi
    0x8b, 0xf0,                   // mov esi, eax
    0x83, 0x7e, 0x0c, 0x00,       // cmp dword [esi+12], 0
    0x75, 0x0c,                   // jne +12 (simple)
    0xff, 0x76, 0x08,             // push dword [esi+8] (PTP_WORK)
    0xff, 0x76, 0x04,             // push dword [esi+4] (Context)
    0x6a, 0x01,                   // push 1 (PTP_CALLBACK_INSTANCE)
    0xff, 0x16,                   // call dword [esi+0]
    0xeb, 0x07,                   // jmp +7 (done)
    // simple:
    0xff, 0x76, 0x04,             // push dword [esi+4] (Context)
    0x6a, 0x01,                   // push 1 (PTP_CALLBACK_INSTANCE)
    0xff, 0x16,                   // call dword [esi+0]
    // done:
    0x56,                         // push esi (rec)
    0xe8, 0, 0, 0, 0,             // call done_thunk
    0x5e,                         // pop esi
    0x31, 0xc0,                   // xor eax, eax
    0xc2, 0x04, 0x00,             // ret 4
  };
  constexpr size_t kCallOff = 33;
  uint32_t call_next = g_tp_tramp + kCallOff + 5;
  int32_t rel = int32_t(done_thunk - call_next);
  memcpy(code + kCallOff + 1, &rel, 4);
  memcpy(p, code, sizeof code);
  return g_tp_tramp;
}
}  // namespace

API("saif_pe", TpWorkDone, 1) {
  uint32_t rec = rt.arg(0);
  if (rec >= 0x10000) {
    uint32_t wid = rt.g.at<uint32_t>(rec + 8);
    auto it = g_tp_works.find(wid);
    if (it != g_tp_works.end()) {
      if (it->second.active > 0) it->second.active--;
      if (it->second.closed && it->second.active == 0) g_tp_works.erase(it);
    }
    rt.g.heap_free(rec);
  }
  return 0;
});

API("kernel32", CreateThreadpoolWork, 3) {
  uint32_t fn = rt.arg(0), ctx = rt.arg(1);
  if (!fn) return 0;
  uint32_t id = g_tp_next_id++;
  g_tp_works[id] = {fn, ctx, 0, false};
  return id;
});

API("kernel32", SubmitThreadpoolWork, 1) {
  uint32_t id = rt.arg(0);
  auto it = g_tp_works.find(id);
  if (it == g_tp_works.end()) return 0;
  uint32_t tramp = ensure_tp_trampoline(rt);
  uint32_t rec = rt.g.heap_alloc(16, true);
  rt.g.at<uint32_t>(rec + 0) = it->second.fn;
  rt.g.at<uint32_t>(rec + 4) = it->second.ctx;
  rt.g.at<uint32_t>(rec + 8) = id;
  rt.g.at<uint32_t>(rec + 12) = 0;
  it->second.active++;
  rt.new_thread(tramp, rec, 1u << 20, false);
  return 0;
});

API("kernel32", WaitForThreadpoolWorkCallbacks, 2) {
  uint32_t id = rt.arg(0);
  auto it = g_tp_works.find(id);
  if (it == g_tp_works.end() || it->second.active == 0) return 0;
  rt.block_until([id] {
    auto f = g_tp_works.find(id);
    return f == g_tp_works.end() || f->second.active == 0;
  });
  return 0;
});

API("kernel32", CloseThreadpoolWork, 1) {
  uint32_t id = rt.arg(0);
  auto it = g_tp_works.find(id);
  if (it != g_tp_works.end()) {
    it->second.closed = true;
    if (it->second.active == 0) g_tp_works.erase(it);
  }
  return 0;
});

API("kernel32", TrySubmitThreadpoolCallback, 3) {
  uint32_t fn = rt.arg(0), ctx = rt.arg(1);
  if (!fn) return 0;
  uint32_t tramp = ensure_tp_trampoline(rt);
  uint32_t rec = rt.g.heap_alloc(16, true);
  rt.g.at<uint32_t>(rec + 0) = fn;
  rt.g.at<uint32_t>(rec + 4) = ctx;
  rt.g.at<uint32_t>(rec + 8) = 0;
  rt.g.at<uint32_t>(rec + 12) = 1;
  rt.new_thread(tramp, rec, 1u << 20, false);
  return 1;
});

API("kernel32", CallbackMayRunLong, 1) { return 1; });
API("kernel32", FlushProcessWriteBuffers, 0) { return 0; });
API("kernel32", GetCurrentProcessorNumber, 0) { return 0; });
API("kernel32", FreeLibraryWhenCallbackReturns, 2) { return 0; });

API("kernel32", CreateEventExW, 4) {
  uint32_t flags = rt.arg(2);
  KObj o;
  o.type = KObj::Event;
  o.manual = (flags & 1) != 0;
  o.signaled = (flags & 2) != 0;
  return w32().new_handle(o);
});
API("kernel32", CreateSemaphoreExW, 6) {
  KObj o;
  o.type = KObj::Semaphore;
  o.count = int32_t(rt.arg(1));
  o.max = int32_t(rt.arg(2));
  return w32().new_handle(o);
});

API("kernel32", CreateThreadpoolTimer, 3) { return g_tp_next_id++; });
API("kernel32", SetThreadpoolTimer, 4) { return 0; });
API("kernel32", WaitForThreadpoolTimerCallbacks, 2) { return 0; });
API("kernel32", CloseThreadpoolTimer, 1) { return 0; });
API("kernel32", CreateThreadpoolWait, 3) { return g_tp_next_id++; });
API("kernel32", SetThreadpoolWait, 3) { return 0; });
API("kernel32", WaitForThreadpoolWaitCallbacks, 2) { return 0; });
API("kernel32", CloseThreadpoolWait, 1) { return 0; });

}  // namespace gta
