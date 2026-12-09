# Windows packaging: portable zip and NSIS installer.
#
# Staging of the tree itself lives in platform/win32/stage.sh, which the
# `all:` rule in the top-level Makefile calls under `ifdef WIN32`.

WIN32_PACKAGE = koreader-$(DIST)$(KODEDUG_SUFFIX)-$(VERSION).zip
WIN32_INSTALLER = koreader-$(DIST)$(KODEDUG_SUFFIX)-$(VERSION)-installer.exe
NSIS_DIR = $(WIN32_DIR)/nsis

# `all:` prunes the development leftovers from the tree, but keep them out of
# the archive too: `update` is routinely run against a tree that was assembled
# by hand, and the unrenamed MSYS-style `luajit` twin must not ship next to
# `luajit.exe`. Everything else the port left lying around is already covered by
# the top-level exclude lists.
define UPDATE_PATH_EXCLUDES +=
luajit
endef

define UPDATE_GLOBAL_EXCLUDES +=
*.exp
*.lib
*.o
*.a
*.err
*.tmp
endef

# The packer needs a 7-Zip on PATH, and the installer needs NSIS. Both are
# probed rather than assumed.
#
# NOTE: it has to be the MSYS2 `p7zip` build (`pacman -S p7zip`), not the
# upstream Windows 7-Zip. tools/mkrelease.sh decides whether to pass `-l` by
# hashing a throwaway symlink, and Windows 7-Zip resolves that link instead of
# hashing the link string, so it takes the `-l` branch and then rejects `-l` as
# an unknown switch, aborting the run. Windows 7-Zip also prints backslash
# separators in its listings, which `tar --files-from` would take literally and
# turn into corrupt member names. Hence the probe wants a banner that says
# `p7zip Version`, and we put its directory first on PATH for the recipe.
SEVENZIP := $(shell for c in 7z 7zz 7za; do p=$$(type -P $$c 2>/dev/null) || continue; "$$p" i 2>&1 | grep -q 'p7zip Version' && { echo $$p; break; }; done)
MAKENSIS := $(shell type -P makensis 2>/dev/null || type -P makensis.exe 2>/dev/null || ls -1 '/d/apps/installed/nsis/makensis.exe' '/c/Program Files/NSIS/makensis.exe' '/c/Program Files (x86)/NSIS/makensis.exe' 2>/dev/null | head -n 1)

# `all:` resets the staging tree from scratch (`rm -rf $(INSTALL_DIR)/koreader`),
# because MSYS2's `ln -snfr` degrades to a copy and cannot overwrite an existing
# directory. Anything you keep in the release dir -- settings, dictionaries, a
# customised defaults.custom.lua -- has to live outside it or be restored first.
update-win32-zip: all
ifneq (,$(SEVENZIP))
	# Put the p7zip directory first so a Windows 7-Zip later on PATH cannot shadow it.
	@export PATH="$(patsubst %/,%,$(dir $(SEVENZIP))):$$PATH"; $(strip $(call mkupdate,$(WIN32_PACKAGE)))
else
	@echo "ERROR: no usable 7z found. MSYS2's p7zip is required:" >&2
	@echo "  pacman -S p7zip" >&2
	@echo "Windows 7-Zip does not work with tools/mkrelease.sh; see make/win32.mk." >&2
	@exit 1
endif

# The installer ships byte-for-byte the same payload as the portable zip, so it
# is built from that archive instead of re-deriving the exclusion rules.
update-win32-installer: update-win32-zip
ifneq (,$(MAKENSIS))
	bash $(NSIS_DIR)/mkinstaller.sh $(CURDIR)/$(WIN32_PACKAGE) $(CURDIR)/$(WIN32_INSTALLER) \
		'$(MAKENSIS)' $(VERSION) $(RELEASE_DATE)
else
	@echo "ERROR: makensis not found. Install NSIS 3 or set MAKENSIS=/path/to/makensis.exe." >&2
	@exit 1
endif

# Report on what would ship, without packing anything.
win32-check: all
	@bash $(WIN32_DIR)/check.sh $(INSTALL_DIR)/koreader || true

update: update-win32-zip
win32: update-win32-installer

PHONY += update-win32-zip update-win32-installer win32-check win32
