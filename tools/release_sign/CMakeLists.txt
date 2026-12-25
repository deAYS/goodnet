cmake_minimum_required(VERSION 3.24)
# The release signing tool (tools/release_sign). build.ps1 -ReleaseTools builds it into build\release_sign.exe.
project(release_sign LANGUAGES C)

set(MONOCYPHER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/monocypher)
add_executable(release_sign release_sign.c ${MONOCYPHER_DIR}/monocypher.c ${MONOCYPHER_DIR}/monocypher-ed25519.c)
target_include_directories(release_sign PRIVATE ${MONOCYPHER_DIR})
target_compile_options(release_sign PRIVATE /W4)
target_link_libraries(release_sign PRIVATE bcrypt advapi32 crypt32)
