-- Specs for the win32 frontlight backend (frontend/device/win32/powerd.lua).
--
-- The class is driven against a recording fake of device/win32_light, so no
-- FFI, WMI provider or display is touched; the real module's wiring is
-- covered by the standalone probes (tasks_brightness.md E1) and the boot test
-- (E2). commonrequire() has already loaded the *real* powerd through the
-- device, so we replace the light module and reload the class.
local ffi = require("ffi")

describe("Win32PowerD", function()
    if ffi.os ~= "Windows" then
        -- The win32 device stack (posix-shim, generated ffi/SDL3) only
        -- exists in the win32 build tree.
        it("is only exercised in the win32 build", function() end)
        return
    end

    local PowerD, SDL, time
    local Light  -- the fake device/win32_light module
    local calls  -- ordered record of light-engine calls
    local device, uimgr

    local TRACKED_SETTINGS = {
        "frontlight_intensity", "is_frontlight_on", "frontlight_warmth",
        "frontlight_sync_external", "win32_night_light_notified",
    }

    -- Plain functions, dot-style: the real wmi.* methods take no self.
    local function make_fake_light()
        local f = {
            enabled = true,
            wmi_usable = true,
            wmi_cur = 42,     -- panel truth as the shim would report it
            wmi_snap = nil,   -- if set, wmi.set snaps every value to it
            wmi_set_ok = true,
            gamma_ok = true,
            night_ratio = nil,
        }
        f.wmi = {
            available = function() return f.wmi_usable end,
            get = function() return f.wmi_cur end,
            set = function(brightness)
                calls[#calls + 1] = { "wmi.set", brightness }
                if not f.wmi_set_ok then return nil end
                local snapped = f.wmi_snap or brightness
                f.wmi_cur = snapped
                return snapped
            end,
            bounds = function() return 0, 100, 101 end,
        }
        f.gamma_usable = function() return f.gamma_ok end
        f.natural_light_usable = function() return f.gamma_ok end
        f.night_light_hint = function() return f.night_ratio end
        f.apply_gamma = function(brightness, warmth)
            calls[#calls + 1] = { "apply_gamma", brightness, warmth }
            return true
        end
        f.restore_gamma = function()
            calls[#calls + 1] = { "restore_gamma" }
            return true
        end
        return f
    end

    local function make_device()
        local d
        d = {
            frontlight = true,
            natural_light = true,
            hasFrontlight = function() return d.frontlight end,
            hasNaturalLight = function() return d.natural_light end,
            hasNaturalLightApi = function() return d.natural_light end,
            _beforeSuspend = function() d.suspended = true end,
            _afterResume = function() d.resumed = true end,
        }
        return d
    end

    -- Just enough UIManager to observe scheduling and the window stack.
    local function make_uimgr()
        return {
            scheduled = {},
            _window_stack = {},
            scheduleIn = function(self, delay, fn)
                self.scheduled[#self.scheduled + 1] = { delay = delay, fn = fn }
            end,
            show = function() end,
        }
    end

    local function last_call() return calls[#calls] end

    setup(function()
        require("commonrequire")
        disable_plugins()

        calls = {}
        Light = make_fake_light()
        package.replace("device/win32_light", Light)
        PowerD = package.reload("device/win32/powerd")
        SDL = require("ffi/SDL3")
        time = require("ui/time")
    end)

    teardown(function()
        -- Leave the real modules for any spec file that runs after us.
        package.reload("device/win32_light")
        package.reload("device/win32/powerd")
    end)

    before_each(function()
        calls = {}
        Light.wmi_usable = true
        Light.wmi_cur = 42
        Light.wmi_snap = nil
        Light.wmi_set_ok = true
        Light.gamma_ok = true
        Light.night_ratio = nil
        for _, key in ipairs(TRACKED_SETTINGS) do
            G_reader_settings:delSetting(key)
        end
        device = make_device()
        uimgr = make_uimgr()
    end)

    describe("backend selection", function()
        it("prefers the WMI panel backend", function()
            local pd = PowerD:new{ device = device }
            assert.are.equal("wmi", pd.backend)
            assert.are.equal(0, pd.fl_min)
            assert.are.equal(100, pd.fl_max)
        end)

        it("falls back to the gamma ramp when WMI is unusable", function()
            Light.wmi_usable = false
            local pd = PowerD:new{ device = device }
            assert.are.equal("gamma", pd.backend)
            -- A gamma floor of 0 would be a black screen with no way back.
            assert.are.equal(10, pd.fl_min)
            assert.are.equal(100, pd.fl_max)
        end)

        it("selects no backend when neither engine works", function()
            Light.wmi_usable = false
            Light.gamma_ok = false
            -- The honest device flag matches: this is what device.lua probes.
            device.frontlight = false
            local pd = PowerD:new{ device = device }
            assert.is_nil(pd.backend)
        end)
    end)

    describe("wmi startup", function()
        it("adopts the panel's live brightness over the saved one", function()
            Light.wmi_cur = 42
            G_reader_settings:saveSetting("frontlight_intensity", 90)
            G_reader_settings:saveSetting("is_frontlight_on", true)
            local pd = PowerD:new{ device = device }
            assert.are.equal(42, pd.fl_intensity)
            assert.is_true(pd.is_fl_on)
            -- Never fight Windows over brightness at startup.
            assert.are.equal(0, #calls)
        end)

        it("re-asserts a saved warmth on the shared ramp", function()
            G_reader_settings:saveSetting("frontlight_warmth", 30)
            PowerD:new{ device = device }
            assert.are.same({ "apply_gamma", 100, 30 }, last_call())
        end)

        it("falls back to the saved intensity when the WMI read fails", function()
            Light.wmi_cur = nil
            G_reader_settings:saveSetting("frontlight_intensity", 55)
            local pd = PowerD:new{ device = device }
            assert.are.equal(55, pd.hw_intensity)
            assert.is_nil(pd._last_applied)
        end)
    end)

    describe("wmi intensity writes", function()
        it("realines to the level the panel actually accepted", function()
            local pd = PowerD:new{ device = device }
            Light.wmi_snap = 79
            pd:setIntensity(80)
            assert.are.same({ "wmi.set", 80 }, last_call())
            assert.are.equal(79, pd.hw_intensity)
            assert.are.equal(79, pd.fl_intensity)
            assert.are.equal(79, pd._last_applied)
            assert.is_not_nil(pd._last_write_time)
        end)

        it("does not rewrite the panel for an unchanged value", function()
            local pd = PowerD:new{ device = device }
            assert.is_false(pd:setIntensity(pd.fl_intensity))
            assert.are.equal(0, #calls)
        end)

        it("keeps the requested value when the WMI write fails", function()
            local pd = PowerD:new{ device = device }
            Light.wmi_set_ok = false
            pd:setIntensity(80)
            assert.are.equal(80, pd.hw_intensity)
            -- The poll basis must stay on what the panel acknowledged.
            assert.are.equal(42, pd._last_applied)
        end)
    end)

    describe("warmth", function()
        it("rides the ramp as a tint at full brightness on wmi", function()
            local pd = PowerD:new{ device = device }
            pd:setWarmth(50)
            assert.are.same({ "apply_gamma", 100, 50 }, last_call())
        end)

        it("hands the ramp back when warmth goes to zero", function()
            local pd = PowerD:new{ device = device }
            pd:setWarmth(50)
            pd:setWarmth(0)
            assert.are.equal("restore_gamma", last_call()[1])
        end)

        it("caps the native range when the baseline is already warm", function()
            Light.night_ratio = 1.5
            local pd = PowerD:new{ device = device }
            assert.are.equal(60, pd.fl_warmth_max)
            assert.is_true(math.abs(pd.warmth_scale - 100 / 60) < 0.001)
            -- The KO 0-100 slider maps the capped native range to full effect.
            pd:setWarmth(100)
            assert.are.same({ "apply_gamma", 100, 100 }, last_call())
        end)

        it("applies the current brightness on the gamma backend", function()
            Light.wmi_usable = false
            G_reader_settings:saveSetting("frontlight_intensity", 60)
            G_reader_settings:saveSetting("is_frontlight_on", true)
            local pd = PowerD:new{ device = device }
            pd:setWarmth(40)
            assert.are.same({ "apply_gamma", 60, 40 }, last_call())
        end)
    end)

    describe("gamma startup", function()
        it("honors a saved-off state without touching the ramp", function()
            Light.wmi_usable = false
            G_reader_settings:saveSetting("frontlight_intensity", 60)
            G_reader_settings:saveSetting("is_frontlight_on", false)
            G_reader_settings:saveSetting("frontlight_warmth", 20)
            local pd = PowerD:new{ device = device }
            assert.are.equal(0, #calls)
            assert.is_false(pd.is_fl_on)
            assert.are.equal(60, pd.fl_intensity)

            pd:turnOnFrontlight()
            assert.are.same({ "apply_gamma", 60, 20 }, last_call())
            assert.is_true(pd.is_fl_on)

            pd:turnOffFrontlight()
            assert.are.equal(10, last_call()[2])
        end)
    end)

    describe("external-change polling", function()
        it("schedules the AC interval when plugged in", function()
            local s = stub(SDL, "getPowerInfo")
            s.returns(true, true, true, 100)
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            s:revert()
            assert.are.equal(1, #uimgr.scheduled)
            assert.are.equal(5, uimgr.scheduled[1].delay)
        end)

        it("schedules the battery interval when unplugged", function()
            local s = stub(SDL, "getPowerInfo")
            s.returns(true, false, false, 88)
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            s:revert()
            assert.are.equal(1, #uimgr.scheduled)
            assert.are.equal(15, uimgr.scheduled[1].delay)
        end)

        it("adopts a change made outside KOReader", function()
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            Light.wmi_cur = 70
            pd:_external_sync_tick()
            assert.are.equal(70, pd.fl_intensity)
            assert.are.equal(70, pd.hw_intensity)
            assert.are.equal(70, pd._last_applied)
            assert.is_true(pd.is_fl_on)
            -- The chain keeps rescheduling itself.
            assert.are.equal(2, #uimgr.scheduled)
        end)

        it("ignores a read that matches the last applied level", function()
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            pd._last_applied = 70
            Light.wmi_cur = 70
            pd:_external_sync_tick()
            -- The mirrors still sit at the boot value: an equal read must not
            -- trigger an adopt (which would have rewritten fl_intensity to 70).
            assert.are.equal(42, pd.fl_intensity)
            assert.are.equal(70, pd._last_applied)
        end)

        it("suppresses adoption right after its own write, then trusts again", function()
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            pd:setIntensity(80)
            Light.wmi_cur = 55 -- pretend Windows overrode us immediately
            pd:_external_sync_tick()
            assert.are.equal(80, pd.fl_intensity)
            -- Once past the settle window the same read is adopted.
            pd._last_write_time = time.now() - time.s(2)
            pd:_external_sync_tick()
            assert.are.equal(55, pd.fl_intensity)
            assert.are.equal(55, pd._last_applied)
        end)

        it("skips the tick while the frontlight dialog is open", function()
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            uimgr._window_stack[#uimgr._window_stack + 1] = {
                widget = { name = "FrontLightWidget" },
            }
            Light.wmi_cur = 55
            pd:_external_sync_tick()
            assert.are.equal(42, pd._last_applied)
        end)

        it("reschedules but never reads when the setting is off", function()
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            G_reader_settings:saveSetting("frontlight_sync_external", false)
            Light.wmi_cur = 55
            pd:_external_sync_tick()
            assert.are.equal(42, pd._last_applied)
            assert.are.equal(2, #uimgr.scheduled)
        end)

        it("bootstraps the poll basis on the first good read after a failed probe", function()
            Light.wmi_cur = nil
            local pd = PowerD:new{ device = device }
            Light.wmi_cur = 66
            pd:_external_sync_tick()
            assert.are.equal(66, pd._last_applied)
            -- Bootstrap records only; it does not rewrite the UI state.
            assert.are_not.equal(66, pd.fl_intensity)
        end)
    end)

    describe("suspend and resume", function()
        it("hands the ramp back to Windows on suspend", function()
            local pd = PowerD:new{ device = device }
            pd:beforeSuspend()
            assert.are.equal("restore_gamma", last_call()[1])
            assert.is_true(device.suspended)
        end)

        it("re-asserts warmth and adopts panel changes on resume", function()
            local pd = PowerD:new{ device = device }
            pd:setWarmth(40)
            calls = {}
            Light.wmi_cur = 20
            pd:afterResume()
            assert.are.same({ "apply_gamma", 100, 40 }, calls[1])
            assert.are.equal(20, pd._last_applied)
            assert.is_true(device.resumed)
        end)

        it("re-applies the whole state on the gamma backend", function()
            Light.wmi_usable = false
            G_reader_settings:saveSetting("frontlight_intensity", 60)
            G_reader_settings:saveSetting("is_frontlight_on", true)
            local pd = PowerD:new{ device = device }
            calls = {}
            pd:afterResume()
            assert.are.same({ "apply_gamma", 60, 0 }, calls[1])
        end)
    end)

    describe("night light notice", function()
        it("tells the user once and records that it did", function()
            Light.night_ratio = 1.5
            local pd = PowerD:new{ device = device }
            assert.is_not_nil(pd.night_light_detected)
            pd:UIManagerReadyHW(uimgr)
            assert.is_true(G_reader_settings:readSetting("win32_night_light_notified"))
            local found
            for _, job in ipairs(uimgr.scheduled) do
                if job.delay == 2 then found = job end
            end
            assert.is_not_nil(found) -- the delayed InfoMessage
        end)

        it("stays quiet once the user has been told", function()
            Light.night_ratio = 1.5
            G_reader_settings:saveSetting("win32_night_light_notified", true)
            local pd = PowerD:new{ device = device }
            pd:UIManagerReadyHW(uimgr)
            for _, job in ipairs(uimgr.scheduled) do
                assert.are_not.equal(2, job.delay)
            end
        end)
    end)

    describe("saveSettings", function()
        it("persists intensity, on-state and warmth", function()
            local pd = PowerD:new{ device = device }
            pd.fl_intensity = 66
            pd.is_fl_on = true
            pd.fl_warmth = 33
            pd:saveSettings()
            assert.are.equal(66, G_reader_settings:readSetting("frontlight_intensity"))
            assert.is_true(G_reader_settings:readSetting("is_frontlight_on"))
            assert.are.equal(33, G_reader_settings:readSetting("frontlight_warmth"))
        end)
    end)
end)
