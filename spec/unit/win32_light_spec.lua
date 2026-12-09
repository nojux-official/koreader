-- Specs for the win32 gamma-ramp and WMI helpers (frontend/device/win32_light.lua).
--
-- The whole ffi.C surface the module touches (GDI ramp calls + the
-- posix-shim WMI exports) is faked on the proxy table that
-- base/ffi/posix_win32.lua installs as ffi.C, then the module is reloaded.
-- No real display brightness is ever modified; the curve math runs against
-- synthetic ramps so endpoints, monotonicity, warmth ratios and the latching
-- of unsupported backends are all observable.
local ffi = require("ffi")

describe("Win32Light", function()
    if ffi.os ~= "Windows" then
        it("is only exercised in the win32 build", function() end)
        return
    end

    local C = ffi.C
    local Light

    -- Fake-kernel state. All flags are consulted at call time, so tests can
    -- flip them between fresh reloads of the module.
    local cfg
    local writes -- ramp snapshots recorded from SetDeviceGammaRamp
    local probes -- count of WMI probe calls (cache behaviour)

    local FAKE_SYMS = {
        "GetDC", "GetDeviceGammaRamp", "SetDeviceGammaRamp", "ReleaseDC",
        "koreader_wmi_brightness_probe", "koreader_wmi_brightness_info",
        "koreader_wmi_brightness_set", "koreader_wmi_brightness_last_error",
    }

    -- Identity-like synthetic baseline (i*257 spans 0..65535); with cfg.warm,
    -- green is scaled to 60% to mimic Night Light already tinting the ramp.
    local function syn_red(i) return i * 257 end
    local function syn_green(i) return cfg.warm and i * 154 or i * 257 end
    local function syn_blue(i) return i * 231 end

    local function snapshot(ramp)
        local r = ffi.cast("win32_gamma_ramp*", ramp)
        local copy = { red = {}, green = {}, blue = {} }
        for i = 0, 255 do
            copy.red[i] = r.red[i]
            copy.green[i] = r.green[i]
            copy.blue[i] = r.blue[i]
        end
        return copy
    end

    local function install_fakes()
        C.GetDC = function()
            if cfg.getdc_fail then return nil end
            return ffi.cast("void*", 0x1234)
        end
        C.GetDeviceGammaRamp = function(_, ramp)
            if cfg.get_fail then return 0 end
            local r = ffi.cast("win32_gamma_ramp*", ramp)
            for i = 0, 255 do
                r.red[i] = syn_red(i)
                r.green[i] = syn_green(i)
                r.blue[i] = syn_blue(i)
            end
            return 1
        end
        C.SetDeviceGammaRamp = function(_, ramp)
            if cfg.set_fail then return 0 end
            writes[#writes + 1] = snapshot(ramp)
            return 1
        end
        C.ReleaseDC = function() return 1 end
        C.koreader_wmi_brightness_probe = function()
            probes = probes + 1
            return cfg.probe_n
        end
        C.koreader_wmi_brightness_info = function(_, cur, lmin, lmax, lcnt)
            if cfg.info_fail then return 1 end
            cur[0] = cfg.wmi_cur
            if lmin ~= nil then lmin[0] = cfg.level_min end
            if lmax ~= nil then lmax[0] = cfg.level_max end
            if lcnt ~= nil then lcnt[0] = cfg.level_count end
            return 0
        end
        C.koreader_wmi_brightness_set = function(_, brightness, applied)
            if cfg.set_wmi_fail then return 1 end
            applied[0] = cfg.wmi_snap or brightness
            return 0
        end
        C.koreader_wmi_brightness_last_error = function() return 0 end
    end

    local function reset_cfg()
        cfg = {
            getdc_fail = false, get_fail = false, set_fail = false,
            warm = false,
            probe_n = 1, info_fail = false, set_wmi_fail = false,
            wmi_cur = 40, wmi_snap = nil,
            level_min = 0, level_max = 100, level_count = 101,
        }
        writes = {}
        probes = 0
    end

    setup(function()
        require("commonrequire")
        disable_plugins()
        install_fakes()
    end)

    teardown(function()
        for _, sym in ipairs(FAKE_SYMS) do
            rawset(C, sym, nil)
        end
        package.reload("device/win32_light")
    end)

    before_each(function()
        reset_cfg()
        -- Fresh module instance: baseline cache and probe cache start empty.
        Light = package.reload("device/win32_light")
    end)

    describe("gamma capture", function()
        it("reads the desktop ramp without writing it", function()
            assert.is_true(Light.gamma_usable())
            assert.are.equal(0, #writes)
            assert.is_false(Light.ramp_unsupported)
        end)

        it("reports unusable when GetDC fails", function()
            cfg.getdc_fail = true
            assert.is_false(Light.gamma_usable())
            assert.is_true(Light.ramp_unsupported)
        end)

        it("marks the ramp unsupported when the read fails", function()
            cfg.get_fail = true
            assert.is_false(Light.gamma_usable())
            assert.is_true(Light.ramp_unsupported)
            -- Latched: later writes are not even attempted.
            assert.is_false(Light.apply_gamma(50, 0))
            assert.are.equal(0, #writes)
        end)

        it("latches unsupported when a write is refused", function()
            cfg.set_fail = true
            assert.is_false(Light.apply_gamma(50, 0))
            assert.is_true(Light.ramp_unsupported)
            -- restore_gamma then hands back trivially instead of poking GDI.
            assert.is_true(Light.restore_gamma())
            assert.are.equal(0, #writes)
        end)

        it("natural_light_usable pushes the baseline onto itself", function()
            assert.is_true(Light.natural_light_usable())
            assert.are.equal(1, #writes)
            assert.are.equal(syn_red(255), writes[1].red[255])
        end)
    end)

    describe("night light hint", function()
        it("is neutral on an unbiased baseline", function()
            assert.is_true(math.abs(Light.night_light_hint() - 1.0) < 0.001)
        end)

        it("sees the R:G skew of a warm baseline", function()
            cfg.warm = true
            assert.is_true(math.abs(Light.night_light_hint() - 65535 / 39270) < 0.001)
        end)
    end)

    describe("brightness curve", function()
        it("reproduces the baseline at full brightness", function()
            assert.is_true(Light.apply_gamma(100, 0))
            local w = writes[1]
            for _, i in ipairs({ 0, 1, 128, 255 }) do
                assert.are.equal(syn_red(i), w.red[i])
                assert.are.equal(syn_green(i), w.green[i])
                assert.are.equal(syn_blue(i), w.blue[i])
            end
        end)

        it("blacks out at zero brightness", function()
            Light.apply_gamma(0, 0)
            local w = writes[1]
            assert.are.equal(0, w.red[255])
            assert.are.equal(0, w.green[255])
            assert.are.equal(0, w.blue[255])
        end)

        it("is monotonic and never brighter than the baseline", function()
            Light.apply_gamma(50, 0)
            local w = writes[1]
            for i = 1, 255 do
                assert.is_true(w.red[i] >= w.red[i - 1])
                assert.is_true(w.blue[i] >= w.blue[i - 1])
            end
            for _, i in ipairs({ 16, 64, 128, 255 }) do
                assert.is_true(w.red[i] <= syn_red(i))
            end
        end)

        it("follows the fourth root perceptual shaping", function()
            Light.apply_gamma(50, 0)
            local bscale = (0.5) ^ 0.25
            assert.are.equal(math.floor(syn_red(255) * bscale + 0.5), writes[1].red[255])
            assert.are.equal(math.floor(syn_red(128) * bscale + 0.5), writes[1].red[128])
        end)
    end)

    describe("warmth", function()
        it("saturates red and cuts blue at full warmth", function()
            Light.apply_gamma(100, 100)
            local w = writes[1]
            -- 65535 * 1.18 would clip; the clamp must engage.
            assert.are.equal(65535, w.red[255])
            assert.are.equal(math.floor(syn_red(128) * 1.18 + 0.5), w.red[128])
            assert.are.equal(math.floor(syn_green(255) * 0.90 + 0.5), w.green[255])
            assert.are.equal(math.floor(syn_blue(255) * 0.55 + 0.5), w.blue[255])
        end)

        it("dims and tints in one atomic pass", function()
            Light.apply_gamma(50, 100)
            local w = writes[1]
            local bscale = (0.5) ^ 0.25
            assert.are.equal(math.floor(syn_red(255) * bscale * 1.18 + 0.5) > 65535
                             and 65535
                             or math.floor(syn_red(255) * bscale * 1.18 + 0.5),
                             w.red[255])
            assert.are.equal(math.floor(syn_blue(255) * bscale * 0.55 + 0.5), w.blue[255])
        end)

        it("restore_gamma gives the user's curve back", function()
            Light.apply_gamma(30, 70)
            assert.is_true(Light.restore_gamma())
            local w = writes[#writes]
            assert.are.equal(syn_red(255), w.red[255])
            assert.are.equal(syn_green(255), w.green[255])
            assert.are.equal(syn_blue(255), w.blue[255])
        end)
    end)

    describe("wmi facade", function()
        it("latches a healthy probe and answers availability once", function()
            assert.is_true(Light.wmi.available())
            assert.is_true(Light.wmi.available())
            assert.are.equal(1, probes)
        end)

        it("latches a definitive no-provider answer", function()
            cfg.probe_n = 0
            assert.is_false(Light.wmi.available())
            assert.is_false(Light.wmi.available())
            assert.are.equal(1, probes)
        end)

        it("re-probes after a transient failure", function()
            cfg.probe_n = -1
            assert.is_false(Light.wmi.available())
            assert.is_false(Light.wmi.available())
            assert.are.equal(2, probes)
        end)

        it("reports the live brightness", function()
            assert.are.equal(40, Light.wmi.get())
        end)

        it("returns nil when the info call fails", function()
            cfg.info_fail = true
            assert.is_nil(Light.wmi.get())
            assert.is_nil(Light.wmi.bounds())
        end)

        it("surfaces the discrete level array", function()
            cfg.level_min, cfg.level_max, cfg.level_count = 2, 100, 101
            local min, max, count = Light.wmi.bounds()
            assert.are.equal(2, min)
            assert.are.equal(100, max)
            assert.are.equal(101, count)
        end)

        it("falls back to the 0-100 contract for a degenerate Level array", function()
            cfg.level_count = 1
            local min, max, count = Light.wmi.bounds()
            assert.are.equal(0, min)
            assert.are.equal(100, max)
            assert.are.equal(0, count)
        end)

        it("reports what the panel actually applied", function()
            cfg.wmi_snap = 79
            assert.are.equal(79, Light.wmi.set(80))
        end)

        it("returns nil when the set call fails", function()
            cfg.set_wmi_fail = true
            assert.is_nil(Light.wmi.set(80))
        end)
    end)

    describe("input guards", function()
        -- dbg:guard only wraps while debugging is on; wrap happens at require
        -- time, so the module has to be reloaded under turnOn.
        setup(function()
            require("dbg"):turnOn()
            Light = package.reload("device/win32_light")
        end)
        teardown(function()
            require("dbg"):turnOff()
            require("logger"):setLevel(require("logger").levels.warn)
            Light = package.reload("device/win32_light")
        end)

        it("reject out-of-range brightness", function()
            assert.is_false(pcall(Light.apply_gamma, 500, 0))
            assert.is_false(pcall(Light.apply_gamma, -1, 0))
            assert.is_true(pcall(Light.apply_gamma, 50, 0))
        end)

        it("reject out-of-range warmth", function()
            assert.is_false(pcall(Light.apply_gamma, 50, 101))
            assert.is_true(pcall(Light.apply_gamma, 50, 100))
        end)

        it("reject out-of-range WMI writes", function()
            assert.is_false(pcall(Light.wmi.set, 101))
            assert.is_false(pcall(Light.wmi.set, -5))
            assert.is_true(pcall(Light.wmi.set, 50))
        end)
    end)
end)
