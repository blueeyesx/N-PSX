# Uji unit di PC:  make        (menjalankan semua uji)     make boot BIOS=/path/scph1001.bin   (uji boot, opsional)
CXX ?= g++
CXXFLAGS ?= -O2 -Wall -I../inc
CORE = ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp ../src/Gpu.cpp ../src/Cdrom.cpp ../src/Spu.cpp ../src/Mdec.cpp ../src/MemCard.cpp ../src/PsxBus.cpp
TESTS = r3000 gte gpu cdrom pad spu memcard timer mdec state speed

all: $(TESTS:%=run_%) input blocks dynarec screenshot
run_%: test_%.cpp $(CORE)
	$(CXX) $(CXXFLAGS) $< $(CORE) -o /tmp/npsx_test_$*
	@/tmp/npsx_test_$* | tail -1
input: test_input.cpp ../src/InputMap.cpp
	$(CXX) $(CXXFLAGS) test_input.cpp ../src/InputMap.cpp -o /tmp/npsx_test_input
	@/tmp/npsx_test_input | tail -1
screenshot: test_screenshot.cpp ../src/Screenshot.cpp
	$(CXX) $(CXXFLAGS) test_screenshot.cpp ../src/Screenshot.cpp -o /tmp/npsx_test_shot
	@/tmp/npsx_test_shot | tail -1
blocks: test_blocks.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp
	$(CXX) $(CXXFLAGS) test_blocks.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp -o /tmp/npsx_test_blocks
	@/tmp/npsx_test_blocks 600 | tail -1
boot: boot_test.cpp $(CORE)
	$(CXX) $(CXXFLAGS) boot_test.cpp $(CORE) -o /tmp/npsx_boot
	/tmp/npsx_boot $(BIOS) 600 layar.ppm "" audio.wav
dynarec: test_dynarec.cpp arm_emu.h ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp
	$(CXX) $(CXXFLAGS) test_dynarec.cpp ../src/R3000.cpp ../src/R3000Blocks.cpp ../src/R3000Dynarec.cpp ../src/Gte.cpp -o /tmp/npsx_test_dynarec
	@/tmp/npsx_test_dynarec 800 | tail -1
