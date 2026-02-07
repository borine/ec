
CC := gcc
CXX := g++
CFLAGS += -Isrc -Wall -Wextra -Wshadow -Werror -std=gnu99
CXXFLAGS += -Isrc -std=c++0x -Wall -Wno-sign-compare \
    -Wno-unused-local-typedefs -Winit-self -rdynamic \
    -DHAVE_POSIX_MEMALIGN
LDLIBS += -ldl -lm -Wl,-Bstatic -Wl,-Bdynamic -lrt -lpthread \
    -lasound $(shell pkg-config --libs speexdsp)


# Set optimization level.
CFLAGS += -O3
CXXFLAGS += -O3


EC_OBJ = src/audio.o src/fifo.o src/pa_ringbuffer.o src/util.o src/ec.o

all: ec

ec: $(EC_OBJ)
	$(CXX) $(EC_OBJ) $(LDLIBS) -o ec

clean:
	-rm -f src/*.o ec
