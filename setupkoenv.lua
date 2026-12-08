-- Set search path for `require()`.
package.path =
    "common/?.lua;frontend/?.lua;plugins/exporter.koplugin/?.lua;" ..
    package.path
package.cpath =
    "common/?.so;common/?.dll;/usr/lib/lua/?.so;" ..
    package.cpath
-- Setup `ffi.load` override and 'loadlib' helper.
require("ffi/loadlib")
-- Windows: bridge POSIX symbols into `ffi.C` (needs the `libs/` DLL search
-- directory that ffi/loadlib just registered).
require("ffi/posix_win32")
