.DEFAULT_GOAL := dist

WII_BUILD_DIR := build/wii
WII_TOOLCHAIN := $(CURDIR)/Source/cmake/Wii.toolchain.cmake

.PHONY: wii dist clean

wii:
	@if [ ! -f "$(WII_BUILD_DIR)/build.ninja" ]; then \
		cmake -S Source -B "$(WII_BUILD_DIR)" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$(WII_TOOLCHAIN)"; \
	fi
	cmake --build "$(WII_BUILD_DIR)" --target UT99Wii

dist: wii
	cmake -E make_directory dist/apps/ut99wii/System
	cmake -E copy "$(WII_BUILD_DIR)/boot.dol" packaging/wii/meta.xml packaging/wii/icon.png dist/apps/ut99wii/
	cmake -E copy packaging/wii/System/UnrealTournament.ini packaging/wii/System/User.ini dist/apps/ut99wii/System/

clean:
	cmake -E rm -rf "$(WII_BUILD_DIR)" dist
