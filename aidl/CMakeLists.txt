cmake_minimum_required(VERSION 3.22)
project(ViPERAidl LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
get_filename_component(root "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(work "${root}/build/aidl")
# Generated AIDL assertions embed __FILE__ in the installed library.
add_compile_options("-ffile-prefix-map=${root}/=")
set(driver_version VERSION_CODE=${VERSION_CODE} VERSION_NAME="${VERSION_NAME}")
add_subdirectory(../ViPERDSP dsp)
# Some DSP headers and the decoder depend on transitive standard library includes.
target_compile_options(ViPERDSP PRIVATE
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include cstdint -include cstring -include cmath>")
file(GLOB_RECURSE bindings "${work}/generated/android/*.cpp")
add_library(audio_api STATIC ${bindings})
target_include_directories(audio_api PUBLIC "${work}/generated/include"
    "$ENV{ANDROID_HOME}/platforms/android-37.0/optional/libbinder_ndk_cpp"
    "$ENV{ANDROID_HOME}/platforms/android-37/optional/libbinder_ndk_cpp")
target_compile_options(audio_api PRIVATE -Os -ffunction-sections -fdata-sections)
target_link_libraries(audio_api PUBLIC binder_ndk)
add_library(v4a_aidl SHARED Effect.cpp Control.cpp ../src/ViperContext.cpp
    "${work}/generated/viper/fx/IViperControl.cpp")
target_compile_definitions(v4a_aidl PRIVATE ${driver_version})
target_compile_definitions(ViPERDSP PRIVATE ${driver_version})
target_compile_options(v4a_aidl PRIVATE "SHELL:-include cstdint -include cstring -include cmath")
target_include_directories(v4a_aidl PRIVATE ../src ../src/include "${work}")
target_link_libraries(v4a_aidl PRIVATE audio_api ViPERDSP log dl)
target_link_options(v4a_aidl PRIVATE -Wl,-z,nodelete -Wl,--gc-sections -Wl,--exclude-libs,ALL)
