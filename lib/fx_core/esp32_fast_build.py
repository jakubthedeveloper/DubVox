# Extra build script of a library whose code runs on the audio core. On the ESP32 it compiles the library at -O2 with
# link-time optimisation and defines FX_HOT_IN_IRAM, so the functions marked FX_HOT go to internal instruction RAM.
# Why: flash code and the PSRAM delay line share one 32 KB cache; -Os in flash took 133-174 % of the block deadline,
# -O2 + LTO + hot code in IRAM 59-93 % (tasks/D03a-fast-build-and-hot-code-in-iram.md).
#
# Only this library is changed: a library's script runs on a copy of the build environment made for that library.
# LINKFLAGS are never touched here (a library's are added to the program's link); the link must accept LTO objects,
# which platformio.ini arranges with build_unflags = -fno-lto. On the host (native) the script changes nothing.
Import("env")

if env.PioPlatform().name == "espressif32":
    env.ProcessUnFlags("-Os")
    env.Append(CCFLAGS=["-O2", "-flto"], CPPDEFINES=["FX_HOT_IN_IRAM"])
