--[[--
Win32 frontlight helpers.

KOReader assumes a frontlight is a sysfs or ioctl device that only exists on
e-ink readers.  A Windows laptop has two usable stand-ins instead:

* the panel backlight, reachable through the `WmiMonitorBrightness` class in
  the `Root\wmi` namespace.  Talking raw WMI COM from LuaJIT ffi would mean
  hand-declaring a dozen vtables and inheriting whatever apartment SDL picked
  on the main thread, so `libs/posix-shim.dll` wraps the whole dance behind
  the `koreader_wmi_brightness_*` entry points (c.f., platform/win32/posix-shim.c).
* the video stack's gamma ramp (`SetDeviceGammaRamp`), which gives us
  software dimming and colour warmth on *any* display, at the cost of touching
  the desktop ICC curve.

The WMI backend controls brightness only; warmth always rides the ramp, because
WMI has no colour-temperature concept at all.
--]]--

local dbg = require("dbg")
local ffi = require("ffi")
local logger = require("logger")

local M = {}

--- True on the platforms where the shim actually exports these entry points.
M.enabled = ffi.os == "Windows"

if not M.enabled then
    return M
end

-- ffi.C resolves koreader_* through the proxy chain installed by
-- base/ffi/posix_win32.lua (posix-shim first), and GDI is loaded by SDL, so
-- neither ffi.load("gdi32") nor an explicit handle is needed here.
ffi.cdef[[
int koreader_wmi_brightness_probe(void);
int koreader_wmi_brightness_info(int idx, int *current, int *level_min,
                                 int *level_max, int *level_count);
int koreader_wmi_brightness_set(int idx, int brightness, int *applied);
int koreader_wmi_brightness_last_error(void);

void *GetDC(void *hWnd);
int GetDeviceGammaRamp(void *hdc, void *lpRamp);
int SetDeviceGammaRamp(void *hdc, void *lpRamp);
int ReleaseDC(void *hWnd, void *hdc);
]]
-- LuaJIT forbids re-declaring a struct typedef while prototypes are free to
-- repeat, so the named ramp struct only gets declared once per vm.  This
-- keeps the module reloadable (spec suite, dev hot-reload).
if not pcall(ffi.typeof, "win32_gamma_ramp") then
    ffi.cdef[[
typedef struct win32_gamma_ramp {
    unsigned short red[256];
    unsigned short green[256];
    unsigned short blue[256];
} win32_gamma_ramp;
]]
end

local C = ffi.C

-- ---------------------------------------------------------------------------
-- Gamma-ramp backend: software dimming + warmth
-- ---------------------------------------------------------------------------

-- Perceptual shaping: same 4th-root as sysfs_light.lua, so the slider feels
-- like every other KOReader device.
local EXPONENT = 0.25
-- Warmth strength at native warmth 100.  Night Light tops out around 0.5 for
-- blue attenuation; staying below it leaves headroom for stacking.
local BLUE_CUT = 0.45
local RED_BOOST = 0.18
local GREEN_CUT = 0.10
-- A baseline whose top red is this much brighter than its top green is the
-- fingerprint of system Night Light (or a warm ICC profile) already being on.
local NIGHT_LIGHT_RATIO = 1.10

local baseline = nil       -- the user's live ramp, captured once
M.ramp_unsupported = false -- one-shot: GDI refused us, stop trying

--- Capture the desktop's *current* ramp as the baseline.  Mandatory rather
--- than defensive: the readback is the user's ICC curve (measured non-identity
--- on this machine), and overwriting a synthesised linear ramp would destroy
--- their colour calibration.
local function capture_baseline()
    if baseline or M.ramp_unsupported then
        return baseline ~= nil
    end
    local hdc = C.GetDC(nil)
    if hdc == nil then
        M.ramp_unsupported = true
        logger.info("win32_light: GetDC(NULL) failed, gamma backend unusable")
        return false
    end
    local ramp = ffi.new("win32_gamma_ramp")
    if C.GetDeviceGammaRamp(hdc, ramp) == 0 then
        C.ReleaseDC(nil, hdc)
        M.ramp_unsupported = true
        logger.info("win32_light: GetDeviceGammaRamp failed (remote session or virtual display?)")
        return false
    end
    C.ReleaseDC(nil, hdc)
    -- Keep a copy; ffi.new memory is ours.
    baseline = ramp
    return true
end

--- Is the gamma backend usable on this display right now?
function M.gamma_usable()
    return capture_baseline()
end

--- Stronger probe: can we actually *write* a ramp, not just read one?  Pushes
--- the baseline onto itself, which is a visible no-op, so this is safe to call
--- at startup to decide the hasNaturalLight flags.
function M.natural_light_usable()
    if not capture_baseline() or M.ramp_unsupported then
        return false
    end
    local hdc = C.GetDC(nil)
    if hdc == nil then
        return false
    end
    local ok = C.SetDeviceGammaRamp(hdc, baseline) == 1
    C.ReleaseDC(nil, hdc)
    if not ok then
        M.ramp_unsupported = true
        logger.info("win32_light: SetDeviceGammaRamp refused, natural light unusable")
    end
    return ok
end

--- The R:G ratio of the captured baseline at full white, or nil.  Strongly
--- red-shifted means Windows Night Light (or a warm profile) is already on.
function M.night_light_hint()
    if not capture_baseline() then
        return nil
    end
    local g = baseline.green[255]
    if g == 0 then
        return nil
    end
    return baseline.red[255] / g
end

--- Push `brightness` and `warmth` (both 0–100) through the baseline ramp.
--- Both are always applied together: the ramp is a single atomic state, and
--- trying to track "which pass owns which channel" only invites tearing.
function M.apply_gamma(brightness, warmth)
    if not capture_baseline() then
        return false
    end
    brightness = brightness or 100
    warmth = warmth or 0

    local bscale = (brightness / 100) ^ EXPONENT
    local wscale = warmth / 100
    local red_gain = bscale * (1 + RED_BOOST * wscale)
    local green_gain = bscale * (1 - GREEN_CUT * wscale)
    local blue_gain = bscale * (1 - BLUE_CUT * wscale)

    local ramp = ffi.new("win32_gamma_ramp")
    for i = 0, 255 do
        local r = baseline.red[i] * red_gain
        local g = baseline.green[i] * green_gain
        local b = baseline.blue[i] * blue_gain
        ramp.red[i] = r > 65535 and 65535 or (r < 0 and 0 or math.floor(r + 0.5))
        ramp.green[i] = g > 65535 and 65535 or (g < 0 and 0 or math.floor(g + 0.5))
        ramp.blue[i] = b > 65535 and 65535 or (b < 0 and 0 or math.floor(b + 0.5))
    end

    local hdc = C.GetDC(nil)
    if hdc == nil then
        return false
    end
    local ok = C.SetDeviceGammaRamp(hdc, ramp) == 1
    C.ReleaseDC(nil, hdc)
    if not ok then
        -- A display-mode change can invalidate the DC we keep re-deriving,
        -- but a hard "no" means the backend is pointless: latch it.
        M.ramp_unsupported = true
        logger.info("win32_light: SetDeviceGammaRamp failed")
        return false
    end
    return true
end

--- Hand the user's ICC curve back.
function M.restore_gamma()
    if not baseline or M.ramp_unsupported then
        return true
    end
    local hdc = C.GetDC(nil)
    if hdc == nil then
        return false
    end
    local ok = C.SetDeviceGammaRamp(hdc, baseline) == 1
    C.ReleaseDC(nil, hdc)
    return ok
end

-- ---------------------------------------------------------------------------
-- WMI façade over the shim
-- ---------------------------------------------------------------------------

M.wmi = {}

local wmi_probe_cache = nil -- nil = unknown, false = unusable, number = instance count

--- Does this machine have a controllable WMI panel backlight?
function M.wmi.available()
    if wmi_probe_cache == nil then
        local n = C.koreader_wmi_brightness_probe()
        if n > 0 then
            wmi_probe_cache = n
        else
            -- 0 = no provider (desktop), <0 = COM/WMI failure.  Do not latch
            -- failures: the dynamic namespace transiently answers 0 or errors
            -- right after boot and display-mode changes.
            if n == 0 then
                wmi_probe_cache = false
            end
            logger.dbg("win32_light: WMI brightness probe returned", n,
                       "hr", string.format("0x%08x", C.koreader_wmi_brightness_last_error()))
            return false
        end
    end
    return wmi_probe_cache ~= false
end

--- Current panel brightness (0–100), or nil.
function M.wmi.get()
    if not M.wmi.available() then
        return nil
    end
    local cur = ffi.new("int[1]")
    if C.koreader_wmi_brightness_info(0, cur, nil, nil, nil) ~= 0 then
        return nil
    end
    return tonumber(cur[0])
end

--- Discrete level bounds: returns min, max, count.  A healthy provider
--- publishes the full Level[] array; some drivers degenerate it to a scalar,
--- in which case count is 0 and the bounds fall back to the 0–100 contract.
function M.wmi.bounds()
    if not M.wmi.available() then
        return nil
    end
    local cur = ffi.new("int[1]")
    local lmin = ffi.new("int[1]")
    local lmax = ffi.new("int[1]")
    local lcnt = ffi.new("int[1]")
    if C.koreader_wmi_brightness_info(0, cur, lmin, lmax, lcnt) ~= 0 then
        return nil
    end
    local count = tonumber(lcnt[0])
    if count and count >= 2 then
        return tonumber(lmin[0]), tonumber(lmax[0]), count
    end
    return 0, 100, 0
end

--- Request a panel brightness; returns the value the panel actually reports
--- back (the shim snaps to the Level[] array and re-reads CurrentBrightness),
--- or nil on failure.
function M.wmi.set(brightness)
    if not M.wmi.available() then
        return nil
    end
    local applied_val = ffi.new("int[1]")
    if C.koreader_wmi_brightness_set(0, brightness, applied_val) ~= 0 then
        logger.dbg("win32_light: WMI set", brightness, "failed, hr",
                   string.format("0x%08x", C.koreader_wmi_brightness_last_error()))
        return nil
    end
    return tonumber(applied_val[0])
end

-- NOTE: unlike sysfs_light's colon-method guards, these are plain dot-called
-- functions, so the guard receives the arguments directly (no self).
dbg:guard(M.wmi, "set",
          function(brightness)
              assert(brightness >= 0 and brightness <= 100,
                     "Wrong brightness value given!")
          end)
dbg:guard(M, "apply_gamma",
          function(brightness, warmth)
              assert(brightness == nil or (brightness >= 0 and brightness <= 100),
                     "Wrong brightness value given!")
              assert(warmth == nil or (warmth >= 0 and warmth <= 100),
                     "Wrong warmth value given!")
          end)

return M
