.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "Please set PSL1GHT in your environment. export PSL1GHT=<path>")
endif

include $(PSL1GHT)/ppu_rules

TARGET		:=	coopdx-gfx-test
BUILD		:=	build-gfx
SOURCES		:=	gfxtest game/ps3
DATA		:=
INCLUDES	:=	ps3/compat ps3 ps3/sdl

TITLE		:=	coopdx graphics test
APPID		:=	CGFX00001
CONTENTID	:=	UP0001-$(APPID)_00-0000000000000000

G		:=	$(ROOT)/ext/sm64coopdx
DEFINES		:=	-w -fno-strict-aliasing -fwrapv -fsigned-char -DVERSION_US=1 -DF3DEX_GBI_2E=1 -DF3DEX_GBI_SHARED=1 -DNON_MATCHING=1 -DAVOID_UB=1 -DTARGET_PS3=1 -DRSX_READBACK -D_LANGUAGE_C -I$(G)/include -I$(G)/src -I$(G) -I$(G)/build/us_pc -I$(G)/build/us_pc/include -I$(G)/lib/lua/include
CFLAGS		=	-O2 -g -Wall -Wno-unused-function -mcpu=cell $(MACHDEP) $(INCLUDE) $(DEFINES) \
			-include $(CURDIR)/../ps3/compat/ps3compat.h
CXXFLAGS	=	$(CFLAGS) -std=gnu++17 -include $(CURDIR)/../ps3/compat/ps3_mutex.hpp

LDFLAGS		=	$(MACHDEP) -Wl,-Map,$(notdir $@).map

LIBS		:=	-lrsx -lgcm_sys -lsysutil -lz -lrt -llv2 -lm

LIBDIRS		:=	$(PORTLIBS)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export ROOT	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) $(CURDIR)/ext/sm64coopdx/src/pc/gfx
export DEPSDIR	:=	$(CURDIR)/$(BUILD)
export BUILDDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(filter-out slow_log.c platform_ps3.c memory_blocks.c tex_%.c add_%.c kept_%.c presence.c,$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))) gfx_cc.c
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
export LD	:=	$(CXX)
export OFILES	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o)

export INCLUDE	:=	$(foreach dir,$(INCLUDES), -I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			$(LIBPSL1GHT_INC) -I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib) $(LIBPSL1GHT_LIB)

.PHONY: $(BUILD) clean pkg

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/gfxtest.mk

clean:
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).fake.self $(OUTPUT).pkg

pkg:	$(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/gfxtest.mk $(OUTPUT).pkg

else

DEPENDS	:= $(OFILES:.o=.d)

$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
