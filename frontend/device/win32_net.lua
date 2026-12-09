--[[--
Win32 networking helpers.

KOReader's network stack is written against Linux facilities that do not exist
on Windows: `/proc/net/route` for the default gateway, raw ICMP sockets for
ping (which would need admin rights), `/sys/class/net` for radio and carrier
state, and wpa_supplicant for SSID and association.

`libs/posix-shim.dll` exports the equivalent Win32 APIs (iphlpapi/netioapi and
wlanapi) under `koreader_*` names, and this module is the thin LuaJIT ffi
binding plus the `NetInfo` backend that consumes them.
--]]

local bit = require("bit")
local ffi = require("ffi")
local NetInfo = require("ffi/netinfo")

-- Pull in the shared POSIX declarations (struct ifaddrs, sockaddr_ll, ...)
require("ffi/posix_h")

local M = {}

--- True on the platforms where the shim actually exports these entry points.
M.enabled = ffi.os == "Windows"

if not M.enabled then
    return M
end

local C = ffi.C

-- The shim publishes link-layer addresses with this family, because MinGW has
-- no AF_PACKET, and posix_h.lua declares AF_PACKET as 0 (== AF_UNSPEC) for
-- windows_x64, so it cannot be used as a discriminator.
local KO_AF_LINK = 17
-- Mirror of the shim's IFF_WIRELESS, set when IfType is IF_TYPE_IEEE80211.
local KO_IFF_WIRELESS = 0x4000
-- RFC 2863 / ifi_type: IEEE 802.11 wireless
local KO_IF_TYPE_IEEE80211 = 71

local BUFSIZE = 64

ffi.cdef[[
int koreader_get_default_route(const char *ifname, char *out, int outlen);
int koreader_icmp_ping(const char *ip, unsigned int timeout_ms, unsigned int *rtt_ms);
int koreader_wlan_is_on(const char *ifname);
int koreader_wlan_set_radio(const char *ifname, int on);
int koreader_wlan_is_connected(const char *ifname);
int koreader_wlan_ssid(const char *ifname, char *out, int outlen);
int koreader_wlan_disconnect(const char *ifname);
int koreader_wlan_reconnect(const char *ifname);
int koreader_wlan_interface_name(char *out, int outlen);
int koreader_wlan_radio_control(void);
int koreader_open_wifi_settings(void);
]]

-- The shim always targets the first ready 802.11 interface, so the name
-- argument is unused and NULL is fine everywhere.

--- Name of the Wi-Fi adapter (UTF-8 FriendlyName), or nil.
function M.interface_name()
    local buf = ffi.new("char[?]", BUFSIZE)
    local n = C.koreader_wlan_interface_name(buf, BUFSIZE)
    if n <= 0 then
        return nil
    end
    return ffi.string(buf, n)
end

--- Dotted-quad of the default gateway, optionally restricted to `interface`.
function M.default_route(interface)
    local buf = ffi.new("char[?]", BUFSIZE)
    local n = C.koreader_get_default_route(interface, buf, BUFSIZE)
    if n <= 0 then
        return nil
    end
    return ffi.string(buf, n)
end

--- ICMP echo a host. Returns `ok, round_trip_ms`.
function M.ping(ip, timeout_ms)
    local rtt = ffi.new("unsigned int[1]")
    local ok = C.koreader_icmp_ping(ip, timeout_ms or 2000, rtt)
    return ok == 1, tonumber(rtt[0])
end

--- Radio state: true, false, or nil when wlanapi is unavailable.
function M.is_on()
    local state = C.koreader_wlan_is_on(nil)
    if state < 0 then
        return nil
    end
    return state == 1
end

--- Sets the radio. Returns the Win32 error code (0 == success).
function M.set_radio(on)
    return C.koreader_wlan_set_radio(nil, on and 1 or 0)
end

--- Association state: true, false, or nil when wlanapi is unavailable.
function M.is_connected()
    local state = C.koreader_wlan_is_connected(nil)
    if state < 0 then
        return nil
    end
    return state == 1
end

--- The SSID we are currently associated with, or nil.
function M.ssid()
    local buf = ffi.new("char[?]", BUFSIZE)
    local n = C.koreader_wlan_ssid(nil, buf, BUFSIZE)
    if n <= 0 then
        return nil
    end
    return ffi.string(buf, n)
end

--- Drops the current association. Returns the Win32 error code.
function M.disconnect()
    return C.koreader_wlan_disconnect(nil)
end

--- Reconnects using the first saved Windows profile. Returns the error code.
function M.reconnect()
    return C.koreader_wlan_reconnect(nil)
end

--- True when the shim can actually switch the radio (WinRT gave us access).
function M.radio_control()
    return C.koreader_wlan_radio_control() == 1
end

--- Opens the Windows Wi-Fi settings page. Returns true when it launched.
function M.open_settings()
    return C.koreader_open_wifi_settings() == 1
end

-- `ffi/netinfo.lua` only knows how to interpret AF_PACKET (Linux) and
-- AF_LINK (macOS) link-layer addresses, so teach it the shim's format.
local function format_mac(mac)
    return string.format("%02X:%02X:%02X:%02X:%02X:%02X",
                         bit.band(mac[0], 0xFF),
                         bit.band(mac[1], 0xFF),
                         bit.band(mac[2], 0xFF),
                         bit.band(mac[3], 0xFF),
                         bit.band(mac[4], 0xFF),
                         bit.band(mac[5], 0xFF))
end

function NetInfo:_process_ifaddr(ifa)
    if ifa.ifa_addr.sa_family ~= KO_AF_LINK then
        return
    end
    local sll = ffi.cast("struct sockaddr_ll *", ifa.ifa_addr)
    if sll.sll_ifindex == 0 then
        return
    end
    -- Unlike Linux, we can't assert on this: adapters without a physical
    -- address (and short ones) are simply not interesting to us.
    if sll.sll_halen < 6 then
        return
    end

    local iface = {
        name = ffi.string(ifa.ifa_name),
        index = sll.sll_ifindex,
        mac = format_mac(sll.sll_addr),
    }
    if sll.sll_hatype == KO_IF_TYPE_IEEE80211 or bit.band(ifa.ifa_flags, KO_IFF_WIRELESS) ~= 0 then
        -- Device:retrieveNetworkInfo compares against this exact string.
        iface.wireless = "wireless"
        iface.ssid = M.ssid()
    end
    return iface
end

return M
