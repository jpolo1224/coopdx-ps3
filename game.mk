# Packs coopdx.elf (tools/build-game.sh) and pkgfiles/ into coopdx.pkg.
include $(PSL1GHT)/ppu_rules
# The version the PS3 shows for the game: the toolchain's file says 01.00
FIRST_SFO	:=	$(SFOXML)
SFOXML		:=	$(CURDIR)/version.xml
ifeq ($(FIRST_SFO),)
$(error the toolchain names no SFOXML)
endif
$(shell sed 's/01\.00/01.01/g' $(FIRST_SFO) > $(SFOXML))
TITLE		:=	sm64coopdx
APPID		:=	COOPDX001
CONTENTID	:=	UP0001-$(APPID)_00-0000000000000000
BUILDDIR	:=	$(CURDIR)/build-pkg
PKGFILES	:=	$(CURDIR)/pkgfiles
