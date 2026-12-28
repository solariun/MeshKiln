# ============================================================================
#  MeshKiln - pictures to printable STL, on your own machine.
#  SPDX-License-Identifier: MIT
# ----------------------------------------------------------------------------
#  make            bin/meshkiln, the web server (C++11)
#  make engine     build/engine/trellis-cli and meshkiln-finish (needs CMake)
#  make painter    build/painter/bin/sd-cli and sd-server, which draw pictures from words (needs CMake)
#  make splitter   build/splitter/meshkiln-split, which cuts a model into pieces (needs CMake)
#  make models     downloads the weights: WEIGHTS=q8 (default, 9 GB), q4 or f16
#  make run        the server, with ./meshkiln.ini
#  make test       every tests/test_*.cpp
#  make install    under $(PREFIX); for a Linux service use ./install_linux.sh
#  Variables: CXX, CXXFLAGS, PREFIX, JOBS, UPDATE=0 (leave the submodules alone),
#             PAINTER_FLAGS, e.g. -DSD_VULKAN=ON or -DSD_CUDA=ON (Linux); Metal is chosen on a Mac
#             ENGINE_FLAGS, e.g. -DGGML_CUDA=ON or -DGGML_VULKAN=ON (Linux)
# ============================================================================
VERSION := 0.1.0
# Submodules: `make` fetches / updates them first; `make UPDATE=0` leaves them alone.
UPDATE ?= 1
ifeq ($(UPDATE),1)
ifneq ($(wildcard .git),)
SUBMODULES_UPDATED := $(shell git submodule sync --recursive >/dev/null 2>&1; git submodule update --init --recursive >/dev/null 2>&1 || echo "warning: git submodule update failed (offline?); building with the submodules as they are; UPDATE=0 skips this" >&2)
endif
endif

INIX    := external/INIx
TRELLIS := external/trellis.cpp
PAINTER := external/stable-diffusion.cpp
CMAKE   ?= $(firstword $(wildcard /opt/homebrew/bin/cmake) cmake)
JOBS    ?= 6
WEIGHTS ?= q8
PREFIX  ?= /usr/local
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic -MMD -MP -pthread -DMESHKILN_VERSION='"$(VERSION)"' -Isrc -Ibuild/gen -I$(INIX)/include

SRCS  := $(filter-out src/main.cpp,$(wildcard src/*.cpp))
OBJS  := $(SRCS:src/%.cpp=build/obj/%.o)
WEB   := web/index.html web/app.js web/viewer.js web/views.js web/style.css web/icon.svg
LIBINIX := $(INIX)/build/lib/libinix.a
TESTS := $(patsubst tests/%.cpp,build/%,$(wildcard tests/test_*.cpp))

all: bin/meshkiln

bin/meshkiln: build/obj/main.o $(OBJS) $(LIBINIX)
	@mkdir -p $(@D)
	$(CXX) $^ -o $@ -pthread $(LDFLAGS)
$(LIBINIX): $(wildcard $(INIX)/src/* $(INIX)/include/inix/* $(INIX)/web/*)
	$(MAKE) -C $(INIX) build/lib/libinix.a
build/gen/Assets.h: $(WEB) $(LIBINIX)
	@mkdir -p $(@D)
	$(INIX)/build/embed $@ $(WEB)
build/obj/Web.o: build/gen/Assets.h
build/obj/%.o: src/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -c $< -o $@
build/obj/stb.o: src/stb.cpp src/Stb.h
	@mkdir -p $(@D)
	$(CXX) -std=c++11 -O2 -w -isystem $(TRELLIS)/thirdparty/stb -c $< -o $@
build/test_%: tests/test_%.cpp $(OBJS) $(LIBINIX)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS)
# The engine's side is C++17 and its headers are not ours to warn about.
build/test_solid: tests/test_solid.cpp engine/solid.h engine/threads.h $(TRELLIS)/src/tri_bvh.cpp
	@mkdir -p $(@D)
	$(CXX) -O2 -std=c++17 -w -I$(TRELLIS)/include -c $(TRELLIS)/src/tri_bvh.cpp -o build/tri_bvh.o
	$(CXX) -O2 -std=c++17 -Wall -Wextra -pthread -Iengine -isystem $(TRELLIS)/include $< build/tri_bvh.o -o $@ $(LDFLAGS)

engine:
	$(CMAKE) -S $(TRELLIS) -B build/engine -DCMAKE_BUILD_TYPE=Release -DCMAKE_PROJECT_trellis_cpp_INCLUDE=$(CURDIR)/engine/finish.cmake $(ENGINE_FLAGS)
	$(CMAKE) --build build/engine --target trellis-cli trellis-devices meshkiln-finish -j $(JOBS)
# Its own ggml is newer than the engine's, so it is built apart. No web server, video or TLS.
painter:
	$(CMAKE) -S $(PAINTER) -B build/painter -DCMAKE_BUILD_TYPE=Release -DSD_WEBP=OFF -DSD_WEBM=OFF -DSD_OPENSSL=OFF -DSD_SERVER_BUILD_FRONTEND=OFF $(if $(filter Darwin,$(shell uname -s)),-DSD_METAL=ON) $(PAINTER_FLAGS)
	$(CMAKE) --build build/painter --target sd-cli sd-server -j $(JOBS)
# Cuts a model into pieces that snap together. C++17, like the library it uses.
splitter:
	$(CMAKE) -S splitter -B build/splitter -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build build/splitter --target meshkiln-split -j $(JOBS)
models:
	sh tools/get-models.sh $(WEIGHTS) models
run: bin/meshkiln
	./bin/meshkiln
test: $(TESTS) bin/meshkiln
	@set -e; for t in $(TESTS); do $$t; done; sh tests/test_install.sh
install: bin/meshkiln
	install -d $(PREFIX)/bin
	install -m 755 bin/meshkiln $(PREFIX)/bin/
clean:   # the engine takes minutes to build: `rm -rf build/engine` when you mean it
	rm -rf bin build/obj build/gen build/test_*

.PHONY: all engine painter splitter models run test install clean
-include $(wildcard build/obj/*.d)
