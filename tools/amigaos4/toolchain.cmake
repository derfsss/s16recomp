# AmigaOS 4 (PowerPC) with clib4: ppc-amigaos-gcc 15 and the AmigaOS 4 SDK (clib4,
# with SDL3 and zlib in the SDK's local/clib4 folder). Used for the launcher (tools/amigaos4/build.sh launcher).
# (From cps2recomp, as recomp-common is.)
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR powerpc)
set(AMIGAOS4 ON)

set(CMAKE_C_COMPILER ppc-amigaos-gcc)
set(CMAKE_CXX_COMPILER ppc-amigaos-g++)
# (clib4, and AmigaOS's own threads; set as the flags' start, so that a CMAKE_C(XX)_FLAGS given on the command line
# replaces them: give these again with it)
set(CMAKE_C_FLAGS_INIT "-mcrt=clib4 -athread=native")
set(CMAKE_CXX_FLAGS_INIT "-mcrt=clib4 -athread=native")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-mcrt=clib4 -athread=native")

set(OS4_LOCAL /opt/ppc-amigaos/ppc-amigaos/SDK/local)
set(CMAKE_FIND_ROOT_PATH ${OS4_LOCAL}/clib4 ${OS4_LOCAL}/common)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# (SDL3 linked statically. Its CMake files name /SDK/local/clib4, its place on AmigaOS: build.sh links /SDK to the
# cross SDK in the container)
set(SDL3_DIR ${OS4_LOCAL}/clib4/lib/cmake/SDL3)
set(ZLIB_INCLUDE_DIR ${OS4_LOCAL}/clib4/include)
set(ZLIB_LIBRARY ${OS4_LOCAL}/clib4/lib/libz.a)
