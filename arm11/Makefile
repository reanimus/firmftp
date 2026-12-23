#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/base_rules
include $(TOPDIR)/../libraries/libn3ds/libn3ds11.mk

#---------------------------------------------------------------------------------
# TARGET is the name of the output
# BUILD is the directory where object files & intermediate files will be placed
# SOURCES is a list of directories containing source code
# DATA is a list of directories containing data files
# INCLUDES is a list of directories containing header files
#---------------------------------------------------------------------------------
#TARGET		:=	$(notdir $(CURDIR))
BUILD		:=	build
SOURCES		+=	../source ../source/arm11 ../source/ui ../source/sdio ../source/radio ../source/security ../source/network ../libraries/mbedtls/library ../source/ftp ../source/wpa_upstream ../source/wpa_port ../libraries/tf-psa-crypto/core ../libraries/tf-psa-crypto/drivers/builtin/src ../libraries/tf-psa-crypto/extras ../libraries/tf-psa-crypto/platform ../libraries/tf-psa-crypto/utilities ../libraries/tf-psa-generated ../libraries/lwip/src/core ../libraries/lwip/src/core/ipv4 ../libraries/lwip/src/netif ../libraries/lwip/src/apps/mdns ../libraries/lwip/src/apps/sntp
DATA		:=
INCLUDES	+=	../libraries/mbedtls-generated ../libraries/mbedtls/include ../libraries/mbedtls/library 	../libraries/lvgl ../libraries/lvgl/include 	../include ../libraries ../build/generated ../libraries/tf-psa-generated ../libraries/tf-psa-crypto/include ../libraries/tf-psa-crypto/core ../libraries/tf-psa-crypto/dispatch ../libraries/tf-psa-crypto/extras ../libraries/tf-psa-crypto/platform ../libraries/tf-psa-crypto/utilities ../libraries/tf-psa-crypto/drivers/builtin/src ../libraries/tf-psa-crypto/drivers/builtin/include ../libraries/tf-psa-crypto/drivers/pqcp/include ../libraries/lwip/src/include ../libraries/wpa_supplicant/src ../libraries/wpa_supplicant/src/utils
DEFINES		:=	-DMBEDTLS_CONFIG_FILE=\"update_tls_config.h\" -D__ARM11__ -D__3DS__ -DLV_CONF_INCLUDE_SIMPLE -DTF_PSA_CRYPTO_CONFIG_FILE=\"wifi_crypto_config.h\"
ASSETS		:=

ifneq ($(strip $(NO_DEBUG)),)
	DEFINES += -DNDEBUG -DFIRMFTP_RADIO_TRACE=0
else
	DEFINES += -DFIRMFTP_RADIO_TRACE=1 -DFIRMFTP_HEAP_GUARDS=1 -DFIRMFTP_RUNTIME_STATS=1
endif

#---------------------------------------------------------------------------------
# options for code generation
#---------------------------------------------------------------------------------
ARCH	:=	-march=armv6k+vfpv2 -mtune=mpcore -mfloat-abi=hard -mtp=soft -marm -mthumb-interwork -masm-syntax-unified

# Every C and C++ object, owned or imported, builds without warnings and
# without a stack frame above 4 KiB: the application stack is 64 KiB and
# large scratch belongs in owned heap or workspace storage. Exceptions are
# per object, beside the code that needs them (see lvgl.mk); stricter
# per-object limits follow the same pattern (net_https.o below).
WARNINGS	:=	-Wall -Wextra -Werror -Wframe-larger-than=4096

CFLAGS	:=	$(ARCH) -std=c23 -O2 -gdwarf-4 -flto -mword-relocations -ffile-prefix-map=$(PROJECT_ROOT)=. \
			-ffunction-sections -fno-math-errno $(WARNINGS)
CFLAGS	+=	$(INCLUDE) $(DEFINES)

CXXFLAGS	:=	$(ARCH) -std=c++23 -O2 -gdwarf-4 -flto -fno-rtti -fno-exceptions \
				-mword-relocations -ffile-prefix-map=$(PROJECT_ROOT)=. -ffunction-sections -fno-math-errno $(WARNINGS)
CXXFLAGS	+=	$(INCLUDE) $(DEFINES)

ASFLAGS	:=	$(ARCH) -gdwarf-4 -flto $(INCLUDE) $(DEFINES)
# Release code is generated at link time, after inlining has merged frames.
# Apply the same frame limit there; debug builds check each function alone.
LDFLAGS	=	$(ARCH) -gdwarf-4 -flto -Wframe-larger-than=4096 -Werror -specs=../arm11.specs -Wl,-Map,$(TARGET)11.map -nostartfiles

ifeq ($(strip $(NO_DEBUG)),)
	CFLAGS	:=	$(subst -flto,,$(CFLAGS)) -fstack-protector-strong -fno-inline -fstack-usage
	CXXFLAGS	:=	$(subst -flto,,$(CXXFLAGS)) -fstack-protector-strong -fno-inline -fstack-usage
	ASFLAGS	:=	$(subst -flto,,$(ASFLAGS))
	LDFLAGS	:=	$(subst -flto,,$(LDFLAGS)) -fstack-protector-strong -fno-inline -Wl,-wrap=malloc,-wrap=calloc,-wrap=aligned_alloc,-wrap=realloc,-wrap=free,-wrap=PXI_beginCmd,-wrap=PXI_pollCmd
endif

LIBS	:=	-lstdc++ -lm

#---------------------------------------------------------------------------------
# list of directories containing libraries, this must be the top level containing
# include and lib
#---------------------------------------------------------------------------------
LIBDIRS	:=


#---------------------------------------------------------------------------------
# no real need to edit anything past this point unless you need to add additional
# rules for different file extensions
#---------------------------------------------------------------------------------
ifneq ($(BUILD),$(notdir $(CURDIR)))
#---------------------------------------------------------------------------------

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) \
					$(foreach dir,$(DATA),$(CURDIR)/$(dir)) \
					$(foreach dir,$(ASSETS),$(CURDIR)/$(dir))

export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
CPPFILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.cpp)))
# Newlib owns FCRAM. Retain the separate VRAM allocator used by graphics, but
# never link the donor FCRAM pool or its global constructor into this image.
CPPFILES := $(filter-out fcram.cpp,$(CPPFILES))
SFILES		:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.s)))
ASSETFILES	:=	$(foreach dir,$(ASSETS),$(notdir $(wildcard $(dir)/*.png)))
DMA330FILES	:=	$(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.dma330)))
BINFILES	:=	$(foreach dir,$(DATA),$(notdir $(wildcard $(dir)/*.*)))

#---------------------------------------------------------------------------------
# use CXX for linking C++ projects, CC for standard C
#---------------------------------------------------------------------------------
ifeq ($(strip $(CPPFILES)),)
#---------------------------------------------------------------------------------
	export LD	:=	$(CC)
#---------------------------------------------------------------------------------
else
#---------------------------------------------------------------------------------
	export LD	:=	$(CXX)
#---------------------------------------------------------------------------------
endif
#---------------------------------------------------------------------------------

export OFILES_SOURCES 	:=	$(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)

export OFILES_BIN	:=	$(addsuffix .o,$(BINFILES)) $(ASSETFILES:.png=.spla.o)

export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES	:=	$(ASSETFILES:.png=_spla.h) $(addsuffix .h,$(subst .,_,$(BINFILES))) \
					$(addsuffix .h,$(subst .,_,$(DMA330FILES)))

export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) \
					$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
					-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)


.PHONY: $(BUILD) all clean

#---------------------------------------------------------------------------------
all: $(BUILD) $(DEPSDIR)
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(BUILD):
	@mkdir -p $@

ifneq ($(DEPSDIR),$(BUILD))
$(DEPSDIR):
	@mkdir -p $@
endif

#---------------------------------------------------------------------------------
clean:
	@echo clean ...
	@rm -fr $(BUILD) $(OUTPUT)11.bin $(OUTPUT)11.dsp.bin $(OUTPUT)11.fcram.bin $(OUTPUT)11.elf

#---------------------------------------------------------------------------------
else

#---------------------------------------------------------------------------------
# main targets
#---------------------------------------------------------------------------------
# Produce separate images, never a flat binary spanning DSP and AXI addresses.
# Make the DSP side artifact an explicit prerequisite so deleting it is repaired.
$(OUTPUT)11.bin : $(OUTPUT)11.elf $(OUTPUT)11.dsp.bin $(OUTPUT)11.fcram.bin
	@$(OBJCOPY) -O binary -R .fcram_text -R .fcram_rodata -R .ui_text -R .rodata -R .ARM.extab -R ARM.exidx $< $@
	@echo built ... $(notdir $@)

$(OUTPUT)11.dsp.bin : $(OUTPUT)11.elf
	@$(OBJCOPY) -O binary -j .ui_text -j .rodata -j .ARM.extab -j ARM.exidx $< $@
	@echo built ... $(notdir $@)

$(OUTPUT)11.fcram.bin : $(OUTPUT)11.elf
	@$(OBJCOPY) -O binary -j .fcram_text -j .fcram_rodata $< $@
	@echo built ... $(notdir $@)

$(OFILES_SOURCES) : $(HFILES)

include ../lvgl.mk

# Retain section-selection identity under release LTO. These objects share the
# existing executable DSP / non-executable FCRAM mappings; do not inline them
# back into AXI or collect their constant tables into a different load section.
$(filter ssl_%.o x509%.o pk%.o bignum%.o ecp%.o rsa%.o psa_crypto.o psa_crypto_ecp.o psa_crypto_rsa.o psa_crypto_aead.o chacha20.o poly1305.o chachapoly.o gcm.o sha512.o ecdsa.o asn1parse.o net_https.o update.o update_http.o app_update.o update_ca.o aes.o,$(OFILES_SOURCES)): CFLAGS += -fno-lto

# TLS calls are nested under the network/application poll chain. Keep the
# adapter's own frames small in both modes; large scratch belongs to its heap.
# The later option replaces the general limit in WARNINGS.
net_https.o: CFLAGS += -Wframe-larger-than=512 -fstack-usage

$(OUTPUT)11.elf	:	$(OFILES) libfirmftp_lvgl.a

#---------------------------------------------------------------------------------
# you need a rule like this for each extension you use as binary data
#---------------------------------------------------------------------------------
%.bin.o	%_bin.h :	%.bin
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@$(bin2o)

#---------------------------------------------------------------------------------
# rules for conversion of .png to .spla
#---------------------------------------------------------------------------------
define splashConv
	$(eval CURBIN := $*.spla)
	$(eval DEPSFILE := $(DEPSDIR)/$*.spla.d)
	echo "$(CURBIN).o: $< $1" > $(DEPSFILE)
	echo "extern const u8" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"_end[];" > `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u8" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"[];" >> `(echo $(CURBIN) | tr . _)`.h
	echo "extern const u32" `(echo $(CURBIN) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`_size";" >> `(echo $(CURBIN) | tr . _)`.h
	splashtool -f RGB565 -r $1 $(CURBIN)
	bin2s $(CURBIN) | $(AS) -o $*.spla.o
endef

%.spla.o %_spla.h : %.png
	@echo $(notdir $^)
	@$(call splashConv,$^)

#---------------------------------------------------------------------------------
# Rule for conversion of .dma330 to .h
#---------------------------------------------------------------------------------
%_dma330.h :	%.dma330
#---------------------------------------------------------------------------------
	@echo $(notdir $<)
	@dma330as $< $@

#---------------------------------------------------------------------------------
%.elf:
#---------------------------------------------------------------------------------
	@echo linking $(notdir $@)
	@$(LD) $(LDFLAGS) $(OFILES) libfirmftp_lvgl.a $(LIBPATHS) $(LIBS) -o $@
	@$(NM) -CSn $@ > $(notdir $*.lst)

# See ARM9: ignore prior mount paths only when the wrapper forces every object.
ifeq ($(FIRMFTP_FULL_REBUILD),)
-include $(DEPSDIR)/*.d
endif

#---------------------------------------------------------------------------------------
endif
