CC      := gcc
CFLAGS  := -O2 -Wall -Wextra -std=c11 $(shell pkg-config --cflags x11 xfixes xext egl glesv2 libpng16)
LDFLAGS := $(shell pkg-config --libs x11 xfixes xext egl glesv2 libpng16) -lm

TARGET  := aetherdock
SRCS    := src/main.c src/png_loader.c

.PHONY: all clean assets run

all: $(TARGET)

$(TARGET): $(SRCS) src/png_loader.h src/shaders.h
	$(CC) $(CFLAGS) -o $(TARGET) $(SRCS) $(LDFLAGS)

assets:
	python3 prepare_assets.py

run: all assets
	./$(TARGET)

clean:
	rm -f $(TARGET)
