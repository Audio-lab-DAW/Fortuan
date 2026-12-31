# Broken files thrown at every reader of the app (clang's libFuzzer with the address and undefined-behaviour checks): songs,
# MIDI, sound files, sampled instruments, songs of other programs. A project of its own, so that nothing else is built with
# these checks. Run by tools/native-lab/fuzz_check.py. What broke a reader once lies in found/ and is tried first each time.
cmake_minimum_required(VERSION 3.25)
project(fortuan_fuzz LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(N ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(_checks -fsanitize=address,undefined,fuzzer-no-link -fno-sanitize=vptr,function,shift-base -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  -ffunction-sections -gline-tables-only)
add_compile_options(${_checks})
file(GLOB _shine ${N}/third_party/shine/*.c)
file(GLOB _faad ${N}/third_party/faad2/libfaad/*.c)
add_library(fuzz_faad STATIC ${_faad})
target_include_directories(fuzz_faad PUBLIC ${N}/third_party/faad2/include PRIVATE ${N}/third_party/faad2/libfaad)
target_compile_definitions(fuzz_faad PRIVATE HAVE_INTTYPES_H=1 HAVE_MEMCPY=1 HAVE_STRING_H=1 HAVE_LRINTF=1 PACKAGE_VERSION="2.11.4")
target_compile_options(fuzz_faad PRIVATE -w)
add_library(fuzz_shine STATIC ${_shine})
target_include_directories(fuzz_shine PUBLIC ${N}/third_party/shine)
target_compile_options(fuzz_shine PRIVATE -w)
add_executable(fortuan_fuzz readers.cpp beside.cpp ${N}/model/deflate.cpp ${N}/third_party/miniz/miniz.c
  ${N}/app/files/audio.cpp ${N}/app/files/ogg.cpp ${N}/app/files/m4a.cpp ${N}/app/files/alac.cpp
  ${N}/app/loops/rex.cpp ${N}/app/loops/loop_info.cpp ${N}/app/loops/sampled.cpp
  ${N}/app/imports/als_read.cpp ${N}/app/imports/daw_read.cpp ${N}/app/rest/dawproject.cpp
  ${N}/app/pianoroll/midi_file.cpp ${N}/app/song/tempo.cpp)
foreach(_f bitwig_read rpp_read plug_state)   # newer than the rest
  if(EXISTS ${N}/app/imports/${_f}.cpp)
    target_sources(fortuan_fuzz PRIVATE ${N}/app/imports/${_f}.cpp)
  endif()
endforeach()
target_sources(fortuan_fuzz PRIVATE ${N}/app/imports/flp_read.cpp ${N}/app/imports/s1_read.cpp)
target_include_directories(fortuan_fuzz PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/shim ${N}/app ${N}/model ${N}/third_party ${N}/third_party/miniz)
target_compile_options(fortuan_fuzz PRIVATE -w)
target_compile_definitions(fortuan_fuzz PRIVATE MINIZ_NO_ARCHIVE_APIS MINIZ_NO_ZLIB_COMPATIBLE_NAMES MINIZ_NO_STDIO MINIZ_NO_TIME)
target_link_libraries(fortuan_fuzz PRIVATE fuzz_faad fuzz_shine pthread)
# only what a reader needs is linked: the writers beside them want the whole app
target_link_options(fortuan_fuzz PRIVATE -fsanitize=address,undefined,fuzzer -fuse-ld=lld -Wl,--gc-sections)
