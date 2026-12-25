# 4.0 has the MSVC_RUNTIME_CHECKS property (CMP0184), so one target can go without runtime checks.
cmake_minimum_required(VERSION 4.0)
project(wvshim LANGUAGES C CXX)

# Test builds (build.ps1 -Test) export the store's test seams.
option(WVSHIM_TEST "Build the test seams" OFF)

set(WEBVIEW2_VERSION 1.0.4370.26)
set(WEBVIEW2_SHA256 1C0DACAC84B70109B3FD42F90C53A0BA942ABC3A87590D7A4E0CCD86E4A06CF4)
set(WEBVIEW2_PACKAGE ${CMAKE_BINARY_DIR}/Microsoft.Web.WebView2.${WEBVIEW2_VERSION}.nupkg)
set(WEBVIEW2_DIR ${CMAKE_BINARY_DIR}/Microsoft.Web.WebView2.${WEBVIEW2_VERSION})

# A file already there with this hash is not downloaded again.
file(DOWNLOAD
    https://www.nuget.org/api/v2/package/Microsoft.Web.WebView2/${WEBVIEW2_VERSION}
    ${WEBVIEW2_PACKAGE}
    EXPECTED_HASH SHA256=${WEBVIEW2_SHA256}
    TLS_VERIFY ON)
if(NOT EXISTS ${WEBVIEW2_DIR}/build/native/include/WebView2.h)
    file(ARCHIVE_EXTRACT INPUT ${WEBVIEW2_PACKAGE} DESTINATION ${WEBVIEW2_DIR})
endif()

set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)

# A cache made before CMP0184 still has /RTC1 in the flags; the property adds it now.
string(REPLACE "/RTC1" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")

# The store is the hot path of the address box: it is optimised in the debug build too, which
# the tests run, so its times mean something there. Runtime checks cannot go with that. The same goes for Rewind's file.
add_library(wvstore OBJECT store.cpp rewind.cpp store.h wvshim.h)
target_compile_features(wvstore PRIVATE cxx_std_17)
target_compile_definitions(wvstore PRIVATE UNICODE _UNICODE $<$<BOOL:${WVSHIM_TEST}>:WVSHIM_TEST>)
target_compile_options(wvstore PRIVATE /W4 /EHsc "$<$<CONFIG:Debug>:/O2;/Ob2>")
set_property(TARGET wvstore PROPERTY MSVC_RUNTIME_CHECKS "")

# The bundled pages of goodnet:// are embedded at build time (pages_table.cmake), into build/wvshim-gen.
set(PAGES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../pages)
get_filename_component(PAGES_GEN "${CMAKE_BINARY_DIR}/../wvshim-gen" ABSOLUTE)
set(PAGES_TABLE ${PAGES_GEN}/pages_table.cpp)
file(GLOB PAGE_FILES ${PAGES_DIR}/*.html ${PAGES_DIR}/*.css ${PAGES_DIR}/*.js ${PAGES_DIR}/js/*.js)
add_custom_command(
    OUTPUT ${PAGES_TABLE}
    COMMAND ${CMAKE_COMMAND} -DPAGES_DIR=${PAGES_DIR} -DOUTPUT=${PAGES_TABLE} -P ${CMAKE_CURRENT_SOURCE_DIR}/pages_table.cmake
    DEPENDS ${PAGE_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/pages_table.cmake
    COMMENT "Embedding the goodnet:// pages")

# Monocypher (third_party/monocypher, BSD-2-Clause or CC0) gives the Ed25519 check of the updater.
set(MONOCYPHER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../third_party/monocypher)
add_library(wvshim SHARED wvshim.cpp wvshim.h env_internal.h store.h top_script.h volume_script.h page_script.h hide_script.h news_script.h names_script.h content_pages.cpp content_pages.h crx.cpp crx.h crx_fetch.cpp crx_fetch.h extensions.cpp ed25519.cpp sqlite_ro.cpp sqlite_ro.h registry.cpp spelling.cpp walls.cpp uia.cpp agent_net.cpp agent_net.h page_move.cpp covered.cpp picture.cpp picture.h keep_off.cpp keep_off.h files.cpp ${PAGES_TABLE}
    ${MONOCYPHER_DIR}/monocypher.c ${MONOCYPHER_DIR}/monocypher.h ${MONOCYPHER_DIR}/monocypher-ed25519.c ${MONOCYPHER_DIR}/monocypher-ed25519.h)
target_compile_features(wvshim PRIVATE cxx_std_17)
target_compile_definitions(wvshim PRIVATE UNICODE _UNICODE $<$<BOOL:${WVSHIM_TEST}>:WVSHIM_TEST>)
target_compile_options(wvshim PRIVATE /W4 /EHsc)
target_include_directories(wvshim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${MONOCYPHER_DIR} ${WEBVIEW2_DIR}/build/native/include)
target_link_libraries(wvshim PRIVATE
    wvstore
    ${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib
    ole32 user32 gdi32 dwmapi dcomp advapi32 shell32 version windowscodecs shlwapi bcrypt winhttp uiautomationcore oleacc oleaut32 ws2_32 iphlpapi)

# MSBuild's file tracking passes over everything under the user's AppData folders, so in a checkout there a changed
# header built nothing. A changed command line does, so each source has the hash of the headers it includes in its own. The
# script runs again when one of them changes.
function(headers_of file out)
    set(found ${${out}})
    file(STRINGS ${file} lines REGEX "^#include \"")
    foreach(line ${lines})
        string(REGEX MATCH "[^\"]+[.]h" name "${line}")
        set(header ${CMAKE_CURRENT_SOURCE_DIR}/${name})
        if(EXISTS ${header} AND NOT header IN_LIST found)
            list(APPEND found ${header})
            headers_of(${header} found)
        endif()
    endforeach()
    set(${out} ${found} PARENT_SCOPE)
endfunction()
foreach(target wvshim wvstore)
    get_target_property(sources ${target} SOURCES)
    list(FILTER sources INCLUDE REGEX "^[a-z0-9_]+[.]cpp$")
    foreach(source ${sources})
        set(headers "")
        headers_of(${CMAKE_CURRENT_SOURCE_DIR}/${source} headers)
        set(hashes "")
        foreach(header ${headers})
            file(SHA256 ${header} hash)
            string(APPEND hashes ${hash})
        endforeach()
        string(SHA256 hash "${hashes}")
        string(SUBSTRING ${hash} 0 16 hash)
        set_property(SOURCE ${source} APPEND PROPERTY COMPILE_DEFINITIONS WVSHIM_HEADERS=${hash})
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${headers})
    endforeach()
endforeach()
