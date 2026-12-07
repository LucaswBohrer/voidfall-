#---------------------------------------------------------------------------------
# VOIDFALL — Makefile do Nintendo Switch (homebrew .nro)
# Baseado no template oficial devkitPro (examples/switch/templates/application)
#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
# ROMFS is the directory containing data to be added to RomFS, relative to the Makefile
#---------------------------------------------------------------------------------
TARGET		:=	voidfall
BUILD		:=	build
SOURCES		:=	src
DATA		:=	data
INCLUDES	:=	include
ROMFS		:=	romfs
APP_TITLE	:=	VOIDFALL
APP_AUTHOR	:=	Lucas Bohrer
APP_VERSION	:=	0.1.0
APP_ICON	:=	icon.jpg

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE

CFLAGS	:=	-g -Wall -O2 -ffunction-sections \
			$(ARCH) $(DEFINES)

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:= -lSDL2_ttf -lSDL2 -lfreetype -lharfbuzz -lbz2 -lpng16 -lz -lEGL -lglapi -ldrm_nouveau -lm -lstdc++ -lnx

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level
# containing include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:= $(PORTLIBS) $(LIBNX)

#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
			$(foreach dir,$(DATA),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for C projects
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
endif
#---------------------------------------------------------------------------------

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES))
export OFILES_SRC	:=	$(CFILES:.c=.o) $(CPPFILES:.cpp=.o) $(SFILES:.s=.o)
export OFILES 	:=	$(OFILES_BIN) $(OFILES_SRC)
export HFILES_BIN	:=	$(addsuffix .h,$(subst .,_,$(BINFILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

# As regras do devkitPro compilam com $(CPPFLAGS) $(CFLAGS) — é aqui que
# os includes entram (o CFLAGS acima é expandido antes do INCLUDE existir).
export CPPFLAGS	:=	$(INCLUDE) -D__SWITCH__

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

ifeq ($(strip $(CONFIG)),)
	export APP_TITLE	:=	$(APP_TITLE)
	export APP_AUTHOR	:=	$(APP_AUTHOR)
	export APP_VERSION	:=	$(APP_VERSION)
endif

.PHONY: all clean

#---------------------------------------------------------------------------------
# Flags do elf2nro (as regras de %.nro/%.nacp vêm do switch_rules; aqui só
# damos as flags e os pré-requisitos — o ícone e o romfs entram no .nro).
#---------------------------------------------------------------------------------
NROFLAGS	:=	--icon=$(APP_ICON) --nacp=$(OUTPUT).nacp --romfsdir=$(ROMFS)

# "all" precisa ser o PRIMEIRO alvo do arquivo, senão o make usa como
# alvo padrão a linha "$(OUTPUT).nro:" (sem receita) e o build/ não é criado.
all: $(BUILD) $(OUTPUT).nro

$(OUTPUT).nro: $(OUTPUT).nacp $(APP_ICON)

$(OUTPUT).elf: $(OFILES)
	$(LD) $(LDFLAGS) $(OFILES) $(LIBPATHS) $(LIBS) -o $@

$(OFILES_SRC): $(HFILES_BIN)

#---------------------------------------------------------------------------------
$(BUILD):
	@[ -d $@ ] || mkdir -p $@

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).elf $(TARGET).nacp *.o

#---------------------------------------------------------------------------------
# A fonte vai para o romfs (o jogo lê "romfs:/font.ttf" no Switch).
# A cópia canônica vive em assets/font.ttf. Esta regra fica DEPOIS do
# alvo "all" para não virar o alvo padrão do make.
#---------------------------------------------------------------------------------
romfs/font.ttf: assets/font.ttf
	@mkdir -p romfs
	@cp -f $< $@

$(OUTPUT).elf: romfs/font.ttf

#---------------------------------------------------------------------------------
else

.PHONY: all

all: $(OUTPUT).nro

#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------
