--[[--
Windows frontlight backend.

Emulator inherits "hasFrontlight = yes" from the SDL device class, but its
powerd only logs the requested value (c.f., device/sdl/powerd.lua).  Here the
number actually moves something, through whichever backend
`device/win32_light.lua` found usable on this machine:

* "wmi"   — the real panel backlight via the posix-shim exports.  Brightness
            is hardware truth, so we also poll it to follow changes Windows
            makes behind our back (battery saver, hotkeys, the Settings app).
* "gamma" — SetDeviceGammaRamp dimming.  Software-only, but works on any
            display; there is no hardware state to read, so the last saved
            settings describe the initial state, like on Cervantes.

Warmth always rides the gamma ramp, whichever backend owns brightness: the
WMI brightness class has no notion of colour temperature at all.
--]]--

local Win32Light = require("device/win32_light")
local SDLPowerD = require("device/sdl/powerd")
local SDL = require("ffi/SDL3")
local logger = require("logger")
local time = require("ui/time")

-- How long to wait for the panel to settle before trusting a poll again
-- after one of our own writes (WMI readback is already snapped by the shim,
-- but the driver may still be ramping).
local SETTLE_S = 1
-- External-change poll intervals; plugged in, users fiddle with the Windows
-- brightness slider; on battery, Windows itself moves it for battery saver.
local SYNC_INTERVAL_AC = 5
local SYNC_INTERVAL_BATTERY = 15
-- Same threshold win32_light uses to recognise an already-tinted baseline.
local NIGHT_LIGHT_RATIO = 1.10
-- KOReader can only stack warmth on top of Night Light, so cap the range
-- before the ramp saturates and the slider stops doing anything visible.
local NIGHT_LIGHT_WARMTH_MAX = 60

local Win32PowerD = SDLPowerD:new{
    backend = nil,        -- "wmi", "gamma", or nil (no usable light control)
    hw_intensity = 50,    -- last brightness in native (0-100) units
    hw_warmth = 0,        -- last warmth in *native* units (see setWarmthHW)
    initial_is_fl_on = nil, -- consumed once, Cervantes-style
    _last_applied = nil,  -- brightness the panel last acknowledged (poll basis)
    _last_write_time = nil,
    _uimgr = nil,
}

function Win32PowerD:init()
    if Win32Light.wmi.available() then
        self.backend = "wmi"
        self.fl_min = 0
        self.fl_max = 100
    elseif Win32Light.gamma_usable() then
        self.backend = "gamma"
        -- Gamma 0 would be a fully black screen with no way back but the
        -- slider's own edge; keep the floor visible.
        self.fl_min = 10
        self.fl_max = 100
    else
        logger.info("Win32PowerD: no brightness backend usable on this display")
        return
    end

    -- Windows Night Light (or a warm ICC profile) already tints the ramp we
    -- are about to multiply; narrow our range so the two cannot saturate red.
    local ratio = Win32Light.night_light_hint()
    if ratio and ratio > NIGHT_LIGHT_RATIO then
        self.fl_warmth_max = NIGHT_LIGHT_WARMTH_MAX
        self.night_light_detected = ratio
        logger.info("Win32PowerD: warm system baseline detected (R:G ratio",
                    string.format("%.2f", ratio), "), capping native warmth at",
                    self.fl_warmth_max)
    end

    local saved_intensity = G_reader_settings:readSetting("frontlight_intensity")
    local saved_on = G_reader_settings:readSetting("is_frontlight_on")
    -- Stored on the public KOReader scale (0-100), like every other device.
    local saved_warmth = G_reader_settings:readSetting("frontlight_warmth") or 0

    if self.backend == "wmi" then
        -- The panel's live value is the truth; settings only cover a failed read.
        local cur = Win32Light.wmi.get()
        if cur then
            self.hw_intensity = cur
            self._last_applied = cur
        elseif saved_intensity then
            self.hw_intensity = saved_intensity
        end
        -- Never fight Windows over brightness at startup; but if the user
        -- saved a warmth value, re-assert our half of the shared ramp.
        if saved_warmth > 0 then
            Win32Light.apply_gamma(100, saved_warmth)
        end
    else
        self.hw_intensity = saved_intensity or 50
        self.initial_is_fl_on = saved_on
        if saved_on ~= false then
            Win32Light.apply_gamma(self.hw_intensity, saved_warmth)
        end
    end
    -- Keep the native warmth coherent with what frontlightWarmthHW() will
    -- report after BasePowerD:new() has read the saved KO-scale value.
    self.hw_warmth = saved_warmth * self.fl_warmth_max / 100
end

function Win32PowerD:frontlightIntensityHW()
    return self.hw_intensity
end

function Win32PowerD:frontlightWarmthHW()
    -- There is no way to read a colour temperature back off Windows; the last
    -- value we saved is the best available truth (same compromise as Kobo).
    return G_reader_settings:readSetting("frontlight_warmth") or 0
end

function Win32PowerD:isFrontlightOnHW()
    if self.initial_is_fl_on ~= nil then
        -- Only consulted once, right after init(), like on Cervantes.
        local ret = self.initial_is_fl_on
        self.initial_is_fl_on = nil
        return ret
    end
    return self.hw_intensity > self.fl_min
end

function Win32PowerD:setIntensityHW(intensity)
    self.hw_intensity = intensity or self.hw_intensity
    if self.backend == "wmi" then
        local applied = Win32Light.wmi.set(self.hw_intensity)
        if applied then
            -- The shim snaps to the panel's discrete Level[] array; remember
            -- what it actually accepted so the poll does not fight it, and so
            -- the UI shows the level the panel really sits at.
            self.hw_intensity = applied
            self.fl_intensity = applied
            self._last_applied = applied
        else
            logger.dbg("Win32PowerD: WMI brightness write failed, keeping requested value", self.hw_intensity)
        end
        self._last_write_time = time.now()
    elseif self.backend == "gamma" then
        Win32Light.apply_gamma(self.hw_intensity, self:fromNativeWarmth(self.hw_warmth))
    end
    self:_decideFrontlightState()
end

function Win32PowerD:setWarmthHW(warmth)
    -- NOTE: Called with a value on the *native* scale ([0, fl_warmth_max]).
    self.hw_warmth = warmth
    if self.backend == "wmi" then
        -- Brightness belongs to the panel; the ramp carries the tint alone.
        if warmth > 0 then
            Win32Light.apply_gamma(100, self:fromNativeWarmth(warmth))
        else
            Win32Light.restore_gamma()
        end
    elseif self.backend == "gamma" then
        Win32Light.apply_gamma(self.hw_intensity, self:fromNativeWarmth(warmth))
    end
end

function Win32PowerD:saveSettings()
    if self.device:hasFrontlight() then
        -- Store BasePowerD values, not hw_intensity, so that a frontlight
        -- toggled off still remembers the untoggled level for next start
        -- (Cervantes rationale, word for word applicable here).
        G_reader_settings:saveSetting("frontlight_intensity", self.fl_intensity)
        G_reader_settings:saveSetting("is_frontlight_on", self.is_fl_on)
        if self.fl_warmth ~= nil then
            G_reader_settings:saveSetting("frontlight_warmth", self.fl_warmth)
        end
    end
end

-- ---------------------------------------------------------------------------
-- External-change tracking (WMI backend only)
-- ---------------------------------------------------------------------------

--- Whether a dialog that lets the user drive the light is open right now.
--- FrontLightWidget is the successor of the old NaturalLightWidget and embeds
--- it, so matching its name covers both.
function Win32PowerD:_frontlight_dialog_open()
    if not self._uimgr then
        return false
    end
    -- NOTE: _window_stack is private-ish, but it is the only place that
    --       knows what is on screen; inspecting it read-only is harmless.
    for _, window in ipairs(self._uimgr._window_stack) do
        if window.widget and window.widget.name == "FrontLightWidget" then
            return true
        end
    end
    return false
end

function Win32PowerD:_adopt_external_brightness(cur)
    logger.info("Win32PowerD: Windows adjusted the panel brightness to", cur)
    self.hw_intensity = cur
    self._last_applied = cur
    -- Native and public scales are identical on the WMI backend (0-100).
    self.fl_intensity = cur
    self:_decideFrontlightState()
    self:updateResumeFrontlightState()
    self:stateChanged()
end

function Win32PowerD:_schedule_external_sync()
    if not self._uimgr then
        return
    end
    local _, _, plugged = SDL.getPowerInfo()
    local interval = plugged and SYNC_INTERVAL_AC or SYNC_INTERVAL_BATTERY
    self._uimgr:scheduleIn(interval, function()
        self:_external_sync_tick()
    end)
end

function Win32PowerD:_external_sync_tick()
    -- Always keep the chain alive, so flipping the setting takes effect
    -- without a restart.
    local reschedule = function() self:_schedule_external_sync() end

    if self.backend ~= "wmi" or G_reader_settings:readSetting("frontlight_sync_external") == false then
        return reschedule()
    end
    -- The widget writes continuously while dragging; adopting mid-drag would
    -- rubber-band the slider.
    if self:_frontlight_dialog_open() then
        return reschedule()
    end
    if self._last_write_time and time.now() - self._last_write_time < time.s(SETTLE_S) then
        return reschedule()
    end

    local cur = Win32Light.wmi.get()
    if cur then
        if self._last_applied == nil then
            -- First successful read after a failed startup probe: bootstrap.
            self._last_applied = cur
        elseif cur ~= self._last_applied then
            self:_adopt_external_brightness(cur)
        end
    end
    reschedule()
end

-- ---------------------------------------------------------------------------
-- Lifecycle hooks
-- ---------------------------------------------------------------------------

function Win32PowerD:UIManagerReadyHW(uimgr)
    self._uimgr = uimgr

    if self.night_light_detected and not G_reader_settings:readSetting("win32_night_light_notified") then
        G_reader_settings:saveSetting("win32_night_light_notified", true)
        -- Let the homescreen settle before interrupting it with a dialog.
        uimgr:scheduleIn(2, function()
            local InfoMessage = require("ui/widget/infomessage")
            local _ = require("gettext")
            uimgr:show(InfoMessage:new{
                text = _([[Windows Night Light (or a warm colour profile) seems to be active.

KOReader dims and tints the screen by multiplying the system gamma curve, so its own warmth control has been limited to avoid over-saturating the image. Turn Night Light off in Windows for the full warmth range.]]),
                unmovable = true,
            })
        end)
    end

    if self.backend == "wmi" then
        self:_schedule_external_sync()
    end
end

function Win32PowerD:beforeSuspend()
    -- The ramp only matters while we are on-screen; hand the user's ICC curve
    -- back so the lock screen looks like Windows, not like KOReader.
    Win32Light.restore_gamma()
    SDLPowerD.beforeSuspend(self)
end

function Win32PowerD:afterResume()
    -- Windows may have reset the ramp during the sleep/display-cycle, so
    -- re-assert our state wholesale (the baseline itself is immutable, see
    -- win32_light.lua's rationale for why re-capturing would be wrong).
    if self.backend == "wmi" then
        if self.hw_warmth > 0 then
            Win32Light.apply_gamma(100, self:fromNativeWarmth(self.hw_warmth))
        end
        -- Adopt whatever battery saver or the user did to the panel meanwhile.
        local cur = Win32Light.wmi.get()
        if cur and self._last_applied and cur ~= self._last_applied then
            self:_adopt_external_brightness(cur)
        end
    elseif self.backend == "gamma" then
        Win32Light.apply_gamma(self.hw_intensity, self:fromNativeWarmth(self.hw_warmth))
    end

    SDLPowerD.afterResume(self)
end

return Win32PowerD
