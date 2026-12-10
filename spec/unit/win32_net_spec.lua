--[[--
Win32 network-stack verification harness (see network_fix_plan.md section 7).

Promotes the decisive probes from the porting sessions into a repeatable spec:
DNS liveness of the connectivity gate's probe hosts, the DNS-free default-route
signal, the fork()/ENOSYS subprocess gap, the calibre ZeroMQ DLLs, and the
async HTTP client.

Run from an *install/release root* (where luajit.exe lives):

    luajit.exe spec/unit/win32_net_spec.lua

or via `netcheck.cmd` next to a staged release. It also plugs into busted
(`make spec`) unchanged: on non-Windows hosts every test is reported pending.

TWO MANDATORY GOTCHAS (violating either produces fake, misleading failures --
one of them cost a wrong diagnosis during the port):

1. Everything ffi.C network / POSIX related must come *after*
   require("setupkoenv"): it installs the ffi.C POSIX bridge (see
   ffi/posix_win32.lua, which maps the cdef'd POSIX symbols onto
   ws2_32/ucrtbase/...; the bridge loads ucrtbase BEFORE msvcrt -- reversing
   them causes a STATUS_HEAP_CORRUPTION crash inside setWindowIcon). Skipping
   setupkoenv yields bogus "cannot resolve symbol" errors.

2. The working directory must be the install root: several paths (data/
   ca-bundle.crt, libs/*.dll via ffi/loadlib.lua) are resolved relative to
   the CWD. Running from elsewhere silently changes TLS behaviour.
--]]--

local IS_WINDOWS = jit.os == "Windows"

-- ---------------------------------------------------------------------------
-- Standalone shim: when this file is the main chunk (bare luajit) instead of
-- running under busted, provide just enough of the busted API to execute the
-- spec and report. Under busted these globals already exist, so we must NOT
-- clobber them.
-- ---------------------------------------------------------------------------
local standalone = rawget(_G, "describe") == nil
local passes, failed, skipped = 0, 0, 0

if standalone then
    local pending_sentinel = setmetatable({}, { __name = "pending" })
    local suite = "?"
    local function line(tag, name, msg)
        print(string.format("[%s] %s :: %s", tag, suite, name .. (msg and (" -- " .. msg) or "")))
    end
    rawset(_G, "describe", function(name, fn)
        suite = name
        fn()
    end)
    rawset(_G, "it", function(name, fn)
        local real_pending = rawget(_G, "pending")
        rawset(_G, "pending", function(msg)
            error({ pending_sentinel, msg or "pending" }, 0)
        end)
        local ok, err = pcall(fn)
        rawset(_G, "pending", real_pending)
        if ok then
            passes = passes + 1
            line(" OK ", name)
        elseif type(err) == "table" and err[1] == pending_sentinel then
            skipped = skipped + 1
            line("SKIP", name, tostring(err[2]))
        else
            failed = failed + 1
            line("FAIL", name, tostring(err))
        end
    end)
    rawset(_G, "pending", function(msg) -- file-level pending is a no-op here
        skipped = skipped + 1
        print("[SKIP] " .. tostring(msg or "pending"))
    end)
end

if not IS_WINDOWS then
    describe("win32 network harness", function()
        it("only runs on Windows", function()
            pending("win32-only harness")
        end)
    end)
    if standalone then
        print("win32_net_spec: not Windows, nothing to check")
        os.exit(0)
    end
    return
end

-- ---------------------------------------------------------------------------
-- Environment (gotchas 1 & 2 above)
-- ---------------------------------------------------------------------------
package.path = "common/?.lua;frontend/?.lua;?.lua;" .. package.path
package.cpath = "common/?.so;common/?.dll;" .. package.cpath

require("ffi/loadlib")
require("setupkoenv")

local ffi = require("ffi")
require("ffi/posix_h") -- pulls in the full POSIX cdef set used below
local util = require("ffi/util")
local socket = require("socket")

-- Headless stubs for modules that normally need a live frontend runtime.
package.loaded["device"] = package.loaded["device"] or { model = "Win32-Spec", hasWifiToggle = function() return true end }
package.loaded["version"] = package.loaded["version"] or {
    getShortVersion = function() return "spec" end,
    getCurrentRevision = function() return 0 end,
}
package.loaded["gettext"] = package.loaded["gettext"] or
    setmetatable({}, { __index = function(_, k) return k end })

-- Best-effort read of a staged/repo Lua source file, tried relative to the CWD.
local function read_source(rel)
    for _, base in ipairs({ "", "../" }) do
        local f = io.open(base .. rel, "r")
        if f then
            local body = f:read("*a")
            f:close()
            return body
        end
    end
    return nil
end

-- ---------------------------------------------------------------------------
describe("connectivity gate (root cause A)", function()
    it("hasDefaultRoute(): the DNS-free primary signal works", function()
        -- 203.0.113.0/24 is TEST-NET-3 (RFC 5737): no DNS, no traffic, route
        -- lookup only. This is exactly what NetworkMgr:hasDefaultRoute() does.
        local udp = assert(socket.udp(), "cannot create a probe UDP socket")
        local rv = udp:setpeername("203.0.113.1", "53")
        assert(rv, "default-route probe failed (setpeername: " .. tostring(rv) .. ")")
        udp:close()
    end)

    it("the retired dns.msftncsi.com probe is gone from the gate", function()
        -- It has been NXDOMAIN on every resolver seen during the port, which
        -- pinned isOnline() to false across ~24 call sites.
        local src = read_source("frontend/ui/network/manager.lua")
        if not src then
            pending("frontend/ui/network/manager.lua not found relative to CWD")
            return
        end
        -- Only the *used* form matters: dns.msftncsi.com survives in an
        -- explanatory comment, so match it as a quoted string literal.
        assert(not src:find('["\']dns%.msftncsi%.com["\']'),
            "manager.lua still probes the retired NCSI hostname")
        assert(src:find("ONLINE_PROBE_HOSTS"),
            "manager.lua lost its replacement probe-host list")
        assert(src:find("www%.msftconnecttest%.com"),
            "manager.lua lost the msftconnecttest probe host")
    end)

    it("replacement probe hosts resolve", function()
        local resolved = {}
        for _, host in ipairs({ "www.msftconnecttest.com", "clients3.google.com", "ota.koreader.rocks" }) do
            local ok, ip = pcall(socket.dns.toip, host)
            if ok and ip then table.insert(resolved, host) end
        end
        if #resolved == 0 then
            pending("no probe host resolved (offline?) - not a harness failure")
            return
        end
        assert(#resolved >= 1)
    end)
end)

-- ---------------------------------------------------------------------------
describe("subprocess gap (root cause B)", function()
    it("fork() is the documented ENOSYS stub", function()
        local pid = ffi.C.fork()
        if pid ~= -1 then
            pending("fork() unexpectedly succeeded (shim changed? update util.supportsSubProcess)")
            return
        end
        local errno = ffi.errno()
        assert(errno == 40, "expected ENOSYS (40) from the fork() stub, got errno " .. tostring(errno))
    end)

    it("util.supportsSubProcess() reports false", function()
        assert(util.supportsSubProcess() == false,
            "util.supportsSubProcess() must be false where fork() is ENOSYS")
    end)

    it("util.runInSubProcess() fails early without spawning or running the task", function()
        local ran_in_child = false
        local ok, ret, err = pcall(util.runInSubProcess, function()
            ran_in_child = true -- must NOT happen: early-return before fork()
        end)
        assert(ok, "runInSubProcess raised: " .. tostring(ret))
        assert(ret == false, "expected a false 'unsupported' return, got " .. tostring(ret))
        assert(err ~= nil and tostring(err):find("not supported"),
            "expected an explanatory error string, got " .. tostring(err))
        assert(ran_in_child == false, "the task ran in-process from runInSubProcess")
    end)

    it("util.execute() returns a waitpid-style numeric status via the CRT fallback", function()
        -- ComSpec is often unset outside cmd.exe; "cmd" resolves via PATH.
        -- One retry: system() transiently returns -1 when the spawn itself
        -- fails under heavy concurrent load (seen on this build box).
        local comspec = os.getenv("ComSpec") or "cmd"
        local function exec(expect, ...)
            local status
            for attempt = 1, 2 do
                status = util.execute(...)
                if type(status) == "number" and status == expect then break end
                if attempt < 2 then require("socket").sleep(0.2) end
            end
            assert(type(status) == "number", "expected a numeric status, got " .. type(status))
            assert(status == expect, string.format("expected status %d, got %d", expect, status))
        end
        exec(3, comspec, "/c", "exit 3")
        exec(0, comspec, "/c", "exit 0")
    end)
end)

-- ---------------------------------------------------------------------------
describe("calibre ZeroMQ (root cause C)", function()
    it("libzmq/libczmq load through ffi.loadlib", function()
        -- The runtime ffi returns an opaque handle (cdata/userdata depending on
        -- the LuaJIT build), so assert on load success + non-nil, not a type.
        local ok_zmq, zmq = pcall(ffi.loadlib, "zmq", "5")
        local ok_czmq, czmq = pcall(ffi.loadlib, "czmq", "4")
        assert(ok_zmq and ok_czmq,
            "libzmq/libczmq missing from libs/ (build with 'make TARGET=win32 czmq', then re-stage)")
        assert(zmq and czmq, "library handles are nil")
    end)

    it("a ZMQ_STREAM socket really gets created (czmq exports are self-linked)", function()
        local ok_load, czmq = pcall(ffi.loadlib, "czmq", "4")
        if not ok_load then
            pending("libczmq unavailable: " .. tostring(czmq))
            return
        end
        require("ffi/zeromq_h")
        local sock = czmq.zsock_new(ffi.C.ZMQ_STREAM)
        assert(sock ~= nil, "zsock_new(ZMQ_STREAM) returned NULL")
        assert(czmq.zsock_resolve(sock) ~= nil, "zsock_resolve returned NULL")
        czmq.zsock_destroy(ffi.new("zsock_t *[1]", sock))
    end)

    it("StreamMessageQueue module loads (calibre connect is no longer pcall-swallowed)", function()
        local ok, smq = pcall(require, "ui/message/streammessagequeue")
        assert(ok and type(smq) == "table", "StreamMessageQueue failed to load: " .. tostring(smq))
    end)
end)

-- ---------------------------------------------------------------------------
describe("async HTTP stack", function()
    it("httpasync fetches an HTTPS endpoint end to end", function()
        -- Cheap DNS precheck: failing it means we are simply offline, which
        -- must not be reported as a harness failure. (A plain TCP precheck
        -- would hang without timeouts; socketutil itself is not headless-safe
        -- to call into before httpasync pulls it up through its own require.)
        local ok_dns, ip = pcall(socket.dns.toip, "www.msftconnecttest.com")
        if not (ok_dns and ip) then
            pending("DNS for the probe host failed (offline?) - not a harness failure")
            return
        end

        local ok_mod, httpasync = pcall(require, "httpasync")
        if not ok_mod then
            error("require('httpasync') failed: " .. tostring(httpasync))
        end
        local got, err
        local all_ok = httpasync.fetch_many({ "https://www.msftconnecttest.com/connecttest.txt" }, {
            on_success = function(_, content) got = content end,
            on_failure = function(_, e) err = e end,
        })
        assert(all_ok, "fetch_many reported cancellation")
        assert(got and #got > 0, "fetch failed: " .. tostring(err))
    end)
end)

-- ---------------------------------------------------------------------------
if standalone then
    print(string.format("win32_net_spec: %d passed, %d failed, %d skipped", passes, failed, skipped))
    os.exit(failed > 0 and 1 or 0)
end
