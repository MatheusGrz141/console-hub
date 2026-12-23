# =============================================================================
# Makefile do app: a "receita" para gerar o .pkg (como os "scripts" de um
# package.json + um bundler). Rodar "make" executa as etapas na ordem certa.
#
# Cadeia de etapas (cada uma depende da anterior):
#   main.cpp/graphics.cpp --clang++--> build/*.o     (codigo de maquina, por arquivo)
#   build/*.o            --ld.lld---> fancontrol.elf (junta tudo num executavel)
#   fancontrol.elf       --create-fself--> eboot.bin (formato que o PS4 aceita executar)
#   metadados            --PkgTool--> sce_sys/param.sfo (nome, ID, versao: o "manifest")
#   lista de arquivos    --create-gp4--> pkg.gp4     (descreve o que vai no pacote)
#   pkg.gp4              --PkgTool--> .pkg           (o instalavel final)
#
# Sintaxe: "alvo: dependencias" e, na linha de baixo (com TAB), o comando.
# $@ = nome do alvo, $< = 1a dependencia, $^ = todas as dependencias.
# =============================================================================

# Metadados do pacote
TITLE      := PS4 Fan Control
VERSION     := 1.50
TITLE_ID    := FANC00001
CONTENT_ID  := IV0000-FANC00001_00-PS4FANCONTROL000

LIBS        := -lc -lkernel -lc++ -lSceVideoOut -lSceSysmodule -lSceFreeType -lScePad -lSceUserService -lSceSystemService
EXTRAFLAGS  := -DGRAPHICS_USES_FONT

ASSETS      := $(wildcard assets/**/*)
TOOLCHAIN   := $(OO_PS4_TOOLCHAIN)
PROJDIR     := fancontrol
INTDIR      := build

# right.sprx vem com os samples do toolchain; se nao achar, o pkg sai sem ele
RIGHT_SPRX  := $(firstword $(shell find $(TOOLCHAIN) -name right.sprx 2>/dev/null))
ABOUT       := $(if $(RIGHT_SPRX),sce_sys/about/right.sprx,)

# OBRIGATORIO: o loader do PS4 retail so abre o eboot se o pacote tiver
# sce_module/libc.prx e sce_module/libSceFios2.prx. Sem eles o console diz
# "dados corrompidos". O toolchain traz versoes "stub" (vazias) nos samples.
LIBC_PRX    := $(firstword $(shell find $(TOOLCHAIN)/samples -path '*sce_module/libc.prx' 2>/dev/null))
FIOS2_PRX   := $(firstword $(shell find $(TOOLCHAIN)/samples -path '*sce_module/libSceFios2.prx' 2>/dev/null))
ifneq ($(MAKECMDGOALS),clean)
$(if $(and $(LIBC_PRX),$(FIOS2_PRX)),,$(error libc.prx/libSceFios2.prx nao encontrados em $(TOOLCHAIN)/samples/*/sce_module))
endif
LIBMODULES  := sce_module/libc.prx sce_module/libSceFios2.prx

CPPFILES    := $(wildcard $(PROJDIR)/*.cpp)
OBJS        := $(patsubst $(PROJDIR)/%.cpp, $(INTDIR)/%.o, $(CPPFILES))

# fan_icc.h / fan_config.h sao compartilhados com o plugin (caminho relativo a app/)
SHARED_INC  := ../plugin/fan_threshold/include

# -O2: otimizacao. Importante aqui porque a tela e desenhada pixel a pixel na CPU.
CFLAGS      := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -c $(EXTRAFLAGS) -I$(SHARED_INC) -isysroot $(TOOLCHAIN) -isystem $(TOOLCHAIN)/include
CXXFLAGS    := $(CFLAGS) -isystem $(TOOLCHAIN)/include/c++/v1
LDFLAGS     := -m elf_x86_64 -pie --script $(TOOLCHAIN)/link.x --eh-frame-hdr -L$(TOOLCHAIN)/lib $(LIBS) $(TOOLCHAIN)/lib/crt1.o

CCX := clang++
LD  := ld.lld
BIN := $(TOOLCHAIN)/bin/linux

_unused := $(shell mkdir -p $(INTDIR))

all: $(CONTENT_ID).pkg

$(CONTENT_ID).pkg: pkg.gp4
	$(BIN)/PkgTool.Core pkg_build $< .

pkg.gp4: eboot.bin $(ABOUT) sce_sys/param.sfo sce_sys/icon0.png $(LIBMODULES) $(ASSETS)
	$(BIN)/create-gp4 -out $@ --content-id=$(CONTENT_ID) --files "$^"

sce_sys/about/right.sprx:
	cp "$(RIGHT_SPRX)" $@

sce_module/libc.prx:
	mkdir -p sce_module
	cp "$(LIBC_PRX)" $@

sce_module/libSceFios2.prx:
	mkdir -p sce_module
	cp "$(FIOS2_PRX)" $@

sce_sys/param.sfo: Makefile
	$(BIN)/PkgTool.Core sfo_new $@
	$(BIN)/PkgTool.Core sfo_setentry $@ APP_TYPE --type Integer --maxsize 4 --value 1
	$(BIN)/PkgTool.Core sfo_setentry $@ APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	$(BIN)/PkgTool.Core sfo_setentry $@ ATTRIBUTE --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	$(BIN)/PkgTool.Core sfo_setentry $@ CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	$(BIN)/PkgTool.Core sfo_setentry $@ DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ SYSTEM_VER --type Integer --maxsize 4 --value 0
	$(BIN)/PkgTool.Core sfo_setentry $@ TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	$(BIN)/PkgTool.Core sfo_setentry $@ TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	$(BIN)/PkgTool.Core sfo_setentry $@ VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'

eboot.bin: $(OBJS)
	$(LD) $(OBJS) -o $(INTDIR)/$(PROJDIR).elf $(LDFLAGS)
	$(BIN)/create-fself -in=$(INTDIR)/$(PROJDIR).elf -out=$(INTDIR)/$(PROJDIR).oelf --eboot "eboot.bin" --paid 0x3800000000000011

$(INTDIR)/%.o: $(PROJDIR)/%.cpp
	$(CCX) $(CXXFLAGS) -o $@ $<

clean:
	rm -rf *.pkg pkg.gp4 sce_sys/param.sfo sce_sys/about/right.sprx sce_module eboot.bin $(INTDIR)

.PHONY: all clean
