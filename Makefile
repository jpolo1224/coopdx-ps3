.SUFFIXES:
ifeq ($(strip $(PSL1GHT)),)
$(error "Please set PSL1GHT in your environment. export PSL1GHT=<path>")
endif

include $(PSL1GHT)/ppu_rules

TARGET		:=	coopnet-test
BUILD		:=	build
SOURCES		:=	source gen/src ps3/compat
DATA		:=
INCLUDES	:=	ps3/compat ps3 gen/include gen/include/juice

TITLE		:=	CoopNet lobby test
APPID		:=	CNTS00001
CONTENTID	:=	UP0001-$(APPID)_00-0000000000000000

DEFINES		:=	-DJUICE_STATIC -DNO_SERVER -DSHA_BIG_ENDIAN=1 -DPS3_EXECUTABLE='"/dev_hdd0/game/CNTS00001/USRDIR/EBOOT.BIN"' -DLOGGING=1
CFLAGS		=	-O2 -g -Wall -Wno-unused-function -mcpu=cell $(MACHDEP) $(INCLUDE) $(DEFINES) \
			-include $(CURDIR)/../ps3/compat/ps3compat.h
CXXFLAGS	=	$(CFLAGS) -std=gnu++17 -include $(CURDIR)/../ps3/compat/ps3_mutex.hpp

LDFLAGS		=	$(MACHDEP) -Wl,-Map,$(notdir $@).map -Wl,--wrap=fopen

LIBS		:=	-lnetctl -lnet -lsysmodule -lsysutil -lrt -llv2 -lm

LIBDIRS		:=	$(PORTLIBS)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)
export BUILDDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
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
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

clean:
	@rm -fr $(BUILD) $(OUTPUT).elf $(OUTPUT).self $(OUTPUT).fake.self $(OUTPUT).pkg

pkg:	$(BUILD)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile $(OUTPUT).pkg

else

DEPENDS	:= $(OFILES:.o=.d)

$(OUTPUT).self: $(OUTPUT).elf
$(OUTPUT).elf: $(OFILES)

-include $(DEPENDS)

endif
