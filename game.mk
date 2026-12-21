# Packs coopdx.elf (tools/build-game.sh) and pkgfiles/ into coopdx.pkg.
include $(PSL1GHT)/ppu_rules
TITLE		:=	sm64coopdx
APPID		:=	COOPDX001
CONTENTID	:=	UP0001-$(APPID)_00-0000000000000000
BUILDDIR	:=	$(CURDIR)/build-pkg
PKGFILES	:=	$(CURDIR)/pkgfiles
