// Modified 2026-12-27 (gta-saif-extended fork): add ANSI IDirectInput8A gamepad/joystick support via SDL3.
// dinput8: keyboard + mouse + SDL3 gamepad/joystick devices. Keyboard/mouse state comes from the input layer.
#include <SDL3/SDL.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <vector>

#include "com.h"
#include "input.h"

namespace gta {

static ComDef IDirectInput8A("dinput8", "IDirectInput8A", {
  "QueryInterface", "AddRef", "Release", "CreateDevice", "EnumDevices", "GetDeviceStatus", "RunControlPanel", "Initialize",
  "FindDevice", "EnumDevicesBySemantics", "ConfigureDevices"});
static ComDef IDirectInputDevice8A("dinput8", "IDirectInputDevice8A", {
  "QueryInterface", "AddRef", "Release", "GetCapabilities", "EnumObjects", "GetProperty", "SetProperty", "Acquire", "Unacquire",
  "GetDeviceState", "GetDeviceData", "SetDataFormat", "SetEventNotification", "SetCooperativeLevel", "GetObjectInfo",
  "GetDeviceInfo", "RunControlPanel", "Initialize", "CreateEffect", "EnumEffects", "GetEffectInfo", "GetForceFeedbackState",
  "SendForceFeedbackCommand", "EnumCreatedEffectObjects", "Escape", "Poll", "SendDeviceData", "EnumEffectsInFile",
  "WriteEffectToFile", "BuildActionMap", "SetActionMap", "GetImageInfo"});

bool dinput_riid_is_wide(Runtime& rt, uint32_t riid);   // dinput_joy.cpp
uint32_t dinput_new_wide(Runtime& rt);
API("dinput8", DirectInput8Create, 5) {
  rt.g.at<uint32_t>(rt.arg(3)) = dinput_riid_is_wide(rt, rt.arg(2)) ? dinput_new_wide(rt) : com_new(rt, "IDirectInput8A");
  return 0;
});

enum { DEV_KEYBOARD = 1, DEV_MOUSE = 2, DEV_JOYSTICK = 3 };

namespace {

struct JoyA {
  SDL_JoystickID id = 0;
  SDL_Gamepad* pad = nullptr;
  SDL_Joystick* js = nullptr;
  int lo = -1000, hi = 1000;
};
std::map<uint32_t, JoyA> g_joys_a;

std::vector<SDL_JoystickID> host_joysticks_a() {
  static bool inited = false;
  if (!inited) {
    inited = true;
    SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
  }
  SDL_UpdateGamepads();
  SDL_UpdateJoysticks();
  std::vector<SDL_JoystickID> out;
  int n = 0;
  if (SDL_JoystickID* ids = SDL_GetJoysticks(&n)) {
    out.assign(ids, ids + n);
    SDL_free(ids);
  }
  return out;
}

void put_a(Runtime& rt, uint32_t dst, uint32_t cap, const char* s) {
  uint32_t n = 0;
  for (; s && s[n] && n + 1 < cap; n++) rt.g.at<uint8_t>(dst + n) = (uint8_t)s[n];
  rt.g.at<uint8_t>(dst + n) = 0;
}

void put_guid_a(Runtime& rt, uint32_t a, uint32_t d1, uint16_t d2, uint16_t d3, std::initializer_list<uint8_t> d4) {
  rt.g.at<uint32_t>(a) = d1; rt.g.at<uint16_t>(a + 4) = d2; rt.g.at<uint16_t>(a + 6) = d3;
  int i = 0; for (uint8_t b : d4) rt.g.at<uint8_t>(a + 8 + i++) = b;
}

void put_dinput_guid_a(Runtime& rt, uint32_t a, uint32_t d1) {
  put_guid_a(rt, a, d1, 0xC9F3, 0x11CF, {0xBF, 0xC7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00});
}

// DIDEVICEINSTANCEA, 580 bytes
void fill_instance_a(Runtime& rt, uint32_t p, SDL_JoystickID id) {
  memset(rt.g.ptr(p), 0, 580);
  rt.g.at<uint32_t>(p) = 580;
  put_guid_a(rt, p + 4, 0x1000u + id, 0x0000, 0x0000, {0, 0, 0, 0, 0, 0, 0, 0});
  uint32_t vid = SDL_GetJoystickVendorForID(id), pid = SDL_GetJoystickProductForID(id);
  put_guid_a(rt, p + 20, (pid << 16) | vid, 0x0000, 0x0000, {0x00, 0x00, 0x50, 0x49, 0x44, 0x56, 0x49, 0x44});
  bool is_pad = SDL_IsGamepad(id);
  rt.g.at<uint32_t>(p + 36) = (is_pad ? (0x15u | (2u << 8)) : (0x14u | (1u << 8))) | 0x10000u;
  const char* name = is_pad ? SDL_GetGamepadNameForID(id) : SDL_GetJoystickNameForID(id);
  put_a(rt, p + 40, 260, name ? name : "Gamepad");
  put_a(rt, p + 300, 260, name ? name : "Gamepad");
  rt.g.at<uint16_t>(p + 576) = 1;
  rt.g.at<uint16_t>(p + 578) = is_pad ? 5 : 4;
}

int scale_axis_a(const JoyA& j, int v) {
  return j.lo + int((int64_t(v) + 32768) * (j.hi - j.lo) / 65535);
}

}  // namespace

COM_METHOD("dinput8", IDirectInput8A, CreateDevice, 3) {
  uint32_t guid = rt.arg(1);
  uint32_t d0 = rt.g.at<uint32_t>(guid);
  if (d0 == 0x6F1D2B61 || d0 == 0x6F1D2B60) {
    int type = d0 == 0x6F1D2B61 ? DEV_KEYBOARD : DEV_MOUSE;
    rt.g.at<uint32_t>(rt.arg(2)) = com_new(rt, "IDirectInputDevice8A", type);
    if (type == DEV_MOUSE) input_set_ready();
    return 0;
  }
  if (d0 >= 0x1000u) {
    SDL_JoystickID id = d0 - 0x1000u;
    JoyA j;
    j.id = id;
    if (SDL_IsGamepad(id)) j.pad = SDL_OpenGamepad(id);
    if (!j.pad) j.js = SDL_OpenJoystick(id);
    if (!j.pad && !j.js) return 0x80004005;
    uint32_t obj = com_new(rt, "IDirectInputDevice8A", DEV_JOYSTICK);
    g_joys_a[obj] = j;
    const char* name = j.pad ? SDL_GetGamepadName(j.pad) : SDL_GetJoystickName(j.js);
    fprintf(stderr, "[dinput] ANSI %s '%s' connected\n", j.pad ? "gamepad" : "joystick", name ? name : "unknown");
    rt.g.at<uint32_t>(rt.arg(2)) = obj;
    return 0;
  }
  return 0x80070057;  // E_INVALIDARG
});
COM_METHOD("dinput8", IDirectInput8A, EnumDevices, 4) {
  uint32_t type = rt.arg(1), cb = rt.arg(2), ref = rt.arg(3);
  if (type != 0 && type != 4) return 0;   // DI8DEVCLASS_ALL / DI8DEVCLASS_GAMECTRL
  auto ids = host_joysticks_a();
  if (ids.empty()) return 0;
  uint32_t buf = rt.g.heap_alloc(580);
  for (SDL_JoystickID id : ids) {
    fill_instance_a(rt, buf, id);
    if (!rt.call_guest(cb, {buf, ref})) break;
  }
  rt.g.heap_free(buf);
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, SetDataFormat, 1) { return 0; });
COM_METHOD("dinput8", IDirectInputDevice8A, SetCooperativeLevel, 2) { return 0; });
COM_METHOD("dinput8", IDirectInputDevice8A, SetProperty, 2) {
  if (com_user0(rt, rt.arg(0)) == DEV_JOYSTICK) {
    uint32_t guid = rt.arg(1), hdr = rt.arg(2);
    auto it = g_joys_a.find(rt.arg(0));
    if (it != g_joys_a.end() && guid == 4 && hdr) {
      it->second.lo = rt.g.at<int32_t>(hdr + 16);
      it->second.hi = rt.g.at<int32_t>(hdr + 20);
    }
  }
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, GetProperty, 2) {
  if (com_user0(rt, rt.arg(0)) != DEV_JOYSTICK) return 0x80004001;
  auto it = g_joys_a.find(rt.arg(0));
  if (it == g_joys_a.end()) return 0x80004005;
  JoyA& j = it->second;
  uint32_t prop = rt.arg(1), h = rt.arg(2);
  if (prop == 4 && h) { rt.g.at<int32_t>(h + 16) = j.lo; rt.g.at<int32_t>(h + 20) = j.hi; return 0; }
  if ((prop == 5 || prop == 7 || prop == 9) && h) { rt.g.at<uint32_t>(h + 16) = 0; return 0; }
  return 0x80004001;
});
COM_METHOD("dinput8", IDirectInputDevice8A, Acquire, 0) { return 0; });
COM_METHOD("dinput8", IDirectInputDevice8A, Unacquire, 0) { return 0; });
COM_METHOD("dinput8", IDirectInputDevice8A, Poll, 0) {
  if (com_user0(rt, rt.arg(0)) == DEV_JOYSTICK) { SDL_UpdateGamepads(); SDL_UpdateJoysticks(); }
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, GetDeviceInfo, 1) {
  if (com_user0(rt, rt.arg(0)) != DEV_JOYSTICK) return 0x80004001;
  auto it = g_joys_a.find(rt.arg(0));
  if (it == g_joys_a.end()) return 0x80004005;
  fill_instance_a(rt, rt.arg(1), it->second.id);
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, EnumObjects, 3) {
  if (com_user0(rt, rt.arg(0)) != DEV_JOYSTICK) return 0;
  auto it = g_joys_a.find(rt.arg(0));
  if (it == g_joys_a.end()) return 0x80004005;
  JoyA& j = it->second;
  uint32_t cb = rt.arg(1), ref = rt.arg(2), flags = rt.arg(3);
  uint32_t o = rt.g.heap_alloc(316);
  static const uint32_t axis_guid[6] = {0xA36D02E0, 0xA36D02E1, 0xA36D02E2, 0xA36D02F4, 0xA36D02F5, 0xA36D02F6};
  static const char* axis_name[6] = {"X Axis", "Y Axis", "Z Axis", "X Rotation", "Y Rotation", "Z Rotation"};
  int n_axes = j.pad ? 6 : std::min(6, SDL_GetNumJoystickAxes(j.js));
  int n_btns = j.pad ? 16 : std::min(32, SDL_GetNumJoystickButtons(j.js));
  int n_povs = j.pad ? 1 : std::min(4, SDL_GetNumJoystickHats(j.js));
  bool go = true;
  auto emit = [&](uint32_t guid1, uint32_t ofs, uint32_t type, const char* name) {
    if (!go) return;
    memset(rt.g.ptr(o), 0, 316);
    rt.g.at<uint32_t>(o) = 316;
    put_dinput_guid_a(rt, o + 4, guid1);
    rt.g.at<uint32_t>(o + 20) = ofs;
    rt.g.at<uint32_t>(o + 24) = type;
    put_a(rt, o + 32, 260, name);
    go = rt.call_guest(cb, {o, ref}) != 0;
  };
  if (flags == 0 || (flags & 0x03)) for (int a = 0; a < n_axes; a++) emit(axis_guid[a], a * 4, 0x02 | (a << 8), axis_name[a]);
  if (flags == 0 || (flags & 0x0c)) for (int b = 0; b < n_btns; b++) { char nm[16]; snprintf(nm, sizeof nm, "Button %d", b); emit(0xA36D02F0, 48 + b, 0x04 | (b << 8), nm); }
  if (flags == 0 || (flags & 0x10)) for (int h = 0; h < n_povs; h++) emit(0xA36D02F2, 32 + h * 4, 0x10 | (h << 8), "Hat Switch");
  rt.g.heap_free(o);
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, GetCapabilities, 1) {
  uint32_t p = rt.arg(1), sz = rt.g.at<uint32_t>(p);
  memset(rt.g.ptr(p + 4), 0, sz - 4);
  rt.g.at<uint32_t>(p + 4) = 1;  // DIDC_ATTACHED
  if (com_user0(rt, rt.arg(0)) == DEV_JOYSTICK) {
    auto it = g_joys_a.find(rt.arg(0));
    if (it != g_joys_a.end()) {
      JoyA& j = it->second;
      rt.g.at<uint32_t>(p + 8) = (j.pad ? (0x15u | (2u << 8)) : (0x14u | (1u << 8))) | 0x10000u;
      rt.g.at<uint32_t>(p + 12) = j.pad ? 6 : std::min(6, SDL_GetNumJoystickAxes(j.js));
      rt.g.at<uint32_t>(p + 16) = j.pad ? 16 : std::min(32, SDL_GetNumJoystickButtons(j.js));
      rt.g.at<uint32_t>(p + 20) = j.pad ? 1 : std::min(4, SDL_GetNumJoystickHats(j.js));
    }
  }
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, GetDeviceState, 2) {
  uint32_t type = com_user0(rt, rt.arg(0)), n = rt.arg(1), buf = rt.arg(2);
  memset(rt.g.ptr(buf), 0, n);
  if (type == DEV_KEYBOARD) input_fill_keyboard(rt.g.ptr(buf), n);
  else if (type == DEV_MOUSE) {
    input_fill_mouse(rt.g.ptr(buf), n);
    static const bool log = getenv("GTA_INPUT_LOG") != nullptr;
    static unsigned polls = 0;
    if (log && n > 12 && rt.g.ptr(buf)[12] && ++polls % 30 == 1) fprintf(stderr, "[input] mouse poll n=%u buttons=%02x %02x %02x game NewMouseState.lmb=%02x\n", n, rt.g.ptr(buf)[12], rt.g.ptr(buf)[13], rt.g.ptr(buf)[14], rt.g.at<uint8_t>(0xb73418));
  } else if (type == DEV_JOYSTICK && n >= 80) {
    auto it = g_joys_a.find(rt.arg(0));
    if (it == g_joys_a.end()) return 0x80004005;
    JoyA& j = it->second;
    SDL_UpdateGamepads();
    SDL_UpdateJoysticks();
    for (int h = 0; h < 4; h++) rt.g.at<uint32_t>(buf + 32 + 4 * h) = 0xffffffffu;
    if (j.pad) {
      // Standard GTA:SA DualShock-compatible layout: LX/LY -> X/Y, RX/RY -> Z/Rz, L2/R2 -> Rx/Ry
      rt.g.at<int32_t>(buf + 0)  = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_LEFTX));
      rt.g.at<int32_t>(buf + 4)  = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_LEFTY));
      rt.g.at<int32_t>(buf + 8)  = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_RIGHTX));
      rt.g.at<int32_t>(buf + 12) = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
      rt.g.at<int32_t>(buf + 16) = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
      rt.g.at<int32_t>(buf + 20) = scale_axis_a(j, SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_RIGHTY));
      bool up = SDL_GetGamepadButton(j.pad, SDL_GAMEPAD_BUTTON_DPAD_UP);
      bool dn = SDL_GetGamepadButton(j.pad, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
      bool lt = SDL_GetGamepadButton(j.pad, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
      bool rt_b = SDL_GetGamepadButton(j.pad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
      uint32_t pov = 0xffffffffu;
      if (up && rt_b) pov = 4500; else if (dn && rt_b) pov = 13500; else if (dn && lt) pov = 22500; else if (up && lt) pov = 31500;
      else if (up) pov = 0; else if (rt_b) pov = 9000; else if (dn) pov = 18000; else if (lt) pov = 27000;
      rt.g.at<uint32_t>(buf + 32) = pov;
      static const SDL_GamepadButton map_btn[12] = {
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
        SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START,
        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
        SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_MISC1,
      };
      for (int b = 0; b < 12; b++) rt.g.at<uint8_t>(buf + 48 + b) = SDL_GetGamepadButton(j.pad, map_btn[b]) ? 0x80 : 0;
      // Also expose triggers as digital buttons 12 & 13 for GTA:SA's accelerate/brake bindings
      rt.g.at<uint8_t>(buf + 48 + 12) = SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000 ? 0x80 : 0;
      rt.g.at<uint8_t>(buf + 48 + 13) = SDL_GetGamepadAxis(j.pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000 ? 0x80 : 0;
    } else if (j.js) {
      int na = std::min(6, SDL_GetNumJoystickAxes(j.js));
      for (int a = 0; a < na; a++) rt.g.at<int32_t>(buf + a * 4) = scale_axis_a(j, SDL_GetJoystickAxis(j.js, a));
      int nh = std::min(4, SDL_GetNumJoystickHats(j.js));
      static const int deg[16] = {-1, 0, 9000, 4500, 18000, -1, 13500, -1, 27000, 31500, -1, -1, 22500, -1, -1, -1};
      for (int h = 0; h < nh; h++) rt.g.at<uint32_t>(buf + 32 + 4 * h) = (uint32_t)deg[SDL_GetJoystickHat(j.js, h) & 15];
      int nb = std::min(n >= 176 ? 128 : 32, SDL_GetNumJoystickButtons(j.js));
      for (int b = 0; b < nb; b++) rt.g.at<uint8_t>(buf + 48 + b) = SDL_GetJoystickButton(j.js, b) ? 0x80 : 0;
    }
  }
  return 0;
});
COM_METHOD("dinput8", IDirectInputDevice8A, GetDeviceData, 4) {
  if (rt.arg(3)) rt.g.at<uint32_t>(rt.arg(3)) = 0;  // no buffered events
  return 0;
});

}  // namespace gta
