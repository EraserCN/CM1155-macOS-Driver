CC = clang
CFLAGS = -Wall -Wextra -O2 -arch arm64 -arch x86_64 $(shell cups-config --cflags)
LDFLAGS = -arch arm64 -arch x86_64 $(shell cups-config --libs)

TARGET = build/rastertopantum

all: $(TARGET)

$(TARGET): src/rastertopantum.c
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -rf build

.PHONY: all clean
