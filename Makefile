.DEFAULT_GOAL := dist

WII_BUILD_DIR := build/wii
WII_PROF_BUILD_DIR := build/wii-prof
WII_TOOLCHAIN := $(CURDIR)/Source/cmake/Wii.toolchain.cmake

.PHONY: wii dist prof clean

wii:
	@if [ ! -f "$(WII_BUILD_DIR)/build.ninja" ]; then \
		cmake -S Source -B "$(WII_BUILD_DIR)" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$(WII_TOOLCHAIN)"; \
	fi
	cmake --build "$(WII_BUILD_DIR)" --target UT99Wii

dist: wii
	cmake -E make_directory dist/apps/ut99wii/System
	cmake -E rm -f dist/apps/ut99wii/System/UnrealTournament.ini dist/apps/ut99wii/System/User.ini
	cmake -E copy "$(WII_BUILD_DIR)/boot.dol" packaging/wii/meta.xml packaging/wii/icon.png dist/apps/ut99wii/

prof:
	@if [ ! -f "$(WII_PROF_BUILD_DIR)/build.ninja" ]; then \
		cmake -S Source -B "$(WII_PROF_BUILD_DIR)" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$(WII_TOOLCHAIN)" \
			-DUT99WII_PROFILE=ON -DUT99WII_LOG_FILE=ON; \
	fi
	cmake --build "$(WII_PROF_BUILD_DIR)" --target UT99Wii
	cmake -E make_directory dist-prof/apps/ut99wii
	cmake -E copy "$(WII_PROF_BUILD_DIR)/boot.dol" packaging/wii/meta.xml packaging/wii/icon.png dist-prof/apps/ut99wii/

clean:
	cmake -E rm -rf "$(WII_BUILD_DIR)" "$(WII_PROF_BUILD_DIR)" build/wii-prof-run dist dist-prof
