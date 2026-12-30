# 业务工程接入 libpanel_link.a 的最小示例 Makefile。
# 源码用 $(CC) 按 C17 编译；因 libpanel_link.a 内部含 C++17，最终链接须用 $(CXX)。

CROSS_COMPILE ?=
ifeq ($(origin CC),default)
CC := $(CROSS_COMPILE)gcc
endif
ifeq ($(origin CXX),default)
CXX := $(CROSS_COMPILE)g++
endif

PANEL_DIR     ?= ..
CFLAGS        ?= -O2 -Wall -Wextra
override CFLAGS += -std=gnu17 -I$(PANEL_DIR)/include
LDFLAGS       ?=
override LDLIBS += $(PANEL_DIR)/lib/libpanel_link.a -lpthread -lm

TARGET        := panel_example
SRCS          := main.c
OBJS          := $(SRCS:.c=.o)

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)
