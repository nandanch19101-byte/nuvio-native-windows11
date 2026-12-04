CC := C:/msys64/ucrt64/bin/gcc.exe
MINGW_INC := C:/msys64/ucrt64/include
MINGW_LIB := C:/msys64/ucrt64/lib

VERSION := 2.0.8
OBJDIR := build/win/obj
BIN := build/win/nuvio-native.exe

SRCS_RAW := $(wildcard src/*.c) $(wildcard src/dts/*.c) win32/win_sys.c
SRCS := $(filter src/qjs.c,$(SRCS_RAW)) $(filter-out src/qjs.c,$(SRCS_RAW))
OBJS := $(addprefix $(OBJDIR)/,$(SRCS:.c=.o))

CFLAGS := -O2 -g -std=gnu11 \
  -include win32/win_compat.h \
  -Iwin32/compat_inc \
  -Isrc \
  -I$(MINGW_INC) \
  -I$(MINGW_INC)/SDL2 \
  -DNV_LINUX_DESKTOP \
  -DNV_WINDOWS \
  -DNV_VERSAO=\"$(VERSION)\" \
  -Wno-deprecated-declarations

LDFLAGS := -L$(MINGW_LIB) \
  -lmingw32 -lSDL2main -lSDL2 -lSDL2_image -lSDL2_ttf \
  -lGLESv2 -lEGL -lz -lws2_32 -lshell32 -ladvapi32 -lm -lpthread

.PHONY: all clean

all: $(BIN)

$(BIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

$(OBJDIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MD -MP -MF $(@:.o=.d) -c $< -o $@

clean:
	rm -rf $(OBJDIR) $(BIN)

-include $(OBJS:.o=.d)
