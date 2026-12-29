cmake_minimum_required(VERSION 3.16)

project(audd
    VERSION 1.6.0
    LANGUAGES C
    DESCRIPTION "Official C SDK for the AudD music recognition API"
)

option(AUDD_BUILD_EXAMPLES "Build example programs" OFF)
option(AUDD_BUILD_TESTS    "Build unit tests"       OFF)
# On Windows, a program that links to a DLL only starts if it finds the DLL, so
# the static library is the default there.
if(WIN32)
    set(AUDD_BUILD_SHARED_DEFAULT OFF)
else()
    set(AUDD_BUILD_SHARED_DEFAULT ON)
endif()
option(AUDD_BUILD_SHARED   "Build shared library"   ${AUDD_BUILD_SHARED_DEFAULT})
option(AUDD_BUILD_STATIC   "Build static library"   ON)

set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
# Default build type for a standalone build only: a project that pulls the
# SDK in with FetchContent / add_subdirectory keeps its own.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR
   AND NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

# --- Dependencies ----------------------------------------------------------
# Prefer pkg-config for libcurl (most flexible across distros), fall back to
# CMake's bundled FindCURL. On Windows, only the latter: a pkg-config that
# happens to be there belongs to another compiler.
if(NOT WIN32)
    find_package(PkgConfig QUIET)
endif()
if(PkgConfig_FOUND)
    pkg_check_modules(CURL libcurl)
endif()
if(NOT CURL_FOUND)
    find_package(CURL REQUIRED)
endif()

# On Windows, the locks come with the system.
set(AUDD_THREADS "")
if(NOT WIN32)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    set(AUDD_THREADS Threads::Threads)
endif()

# --- Sources ---------------------------------------------------------------
set(AUDD_VENDOR_SOURCES
    vendor/cJSON/cJSON.c
)

set(AUDD_SOURCES
    src/audd_platform.c
    src/audd_alloc.c
    src/audd_error.c
    src/audd_md5.c
    src/audd_url.c
    src/audd_json.c
    src/audd_http.c
    src/audd_client.c
    src/audd_recognition.c
    src/audd_enterprise.c
    src/audd_callback.c
    src/audd_streams.c
    src/audd_history.c
    src/audd_longpoll.c
    src/audd_custom_catalog.c
    src/audd_advanced.c
    ${AUDD_VENDOR_SOURCES}
)

set(AUDD_PUBLIC_HEADERS
    include/audd.h
    include/audd_version.h
)

# --- Object library, then shared + static derive from it ------------------
function(audd_compile_settings tgt)
    target_include_directories(${tgt}
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/vendor/cJSON
    )
    target_compile_features(${tgt} PRIVATE c_std_99)
    # Answers and callbacks have a few levels. cJSON's own limit, 1000, needs more
    # stack than the 128 KB that a thread has with musl.
    target_compile_definitions(${tgt} PRIVATE CJSON_NESTING_LIMIT=100)
    if(TARGET CURL::libcurl)
        target_link_libraries(${tgt} PRIVATE CURL::libcurl) # its include folders and definitions
    elseif(CURL_INCLUDE_DIRS)
        target_include_directories(${tgt} PRIVATE ${CURL_INCLUDE_DIRS})
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
    if(WIN32)
        # CJSON_HIDE_SYMBOLS: on Windows, cJSON exports its functions unless it's told not to.
        target_compile_definitions(${tgt} PRIVATE CJSON_HIDE_SYMBOLS _CRT_SECURE_NO_WARNINGS)
    endif()
    if(MSVC)
        target_compile_options(${tgt} PRIVATE /utf-8)
    endif()
    set_target_properties(${tgt} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endfunction()

add_library(audd_objlib OBJECT ${AUDD_SOURCES})
audd_compile_settings(audd_objlib)

# Public targets that add interface deps (libcurl) without duplicating source.
if(AUDD_BUILD_SHARED)
    if(WIN32)
        # A DLL has the functions that were marked as exported when it was
        # compiled, and the static library should have no such marks.
        add_library(audd SHARED ${AUDD_SOURCES})
        audd_compile_settings(audd)
        target_compile_definitions(audd PRIVATE AUDD_BUILDING_DLL INTERFACE AUDD_USING_DLL)
    else()
        add_library(audd SHARED $<TARGET_OBJECTS:audd_objlib>)
    endif()
    target_include_directories(audd
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
    )
    if(TARGET CURL::libcurl)
        target_link_libraries(audd PRIVATE CURL::libcurl)
    else()
        target_link_libraries(audd PRIVATE ${CURL_LIBRARIES})
    endif()
    if(CURL_LDFLAGS_OTHER)
        target_link_options(audd PRIVATE ${CURL_LDFLAGS_OTHER})
    endif()
    target_link_libraries(audd PRIVATE ${AUDD_THREADS})
    set_target_properties(audd PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION ${PROJECT_VERSION_MAJOR}
        OUTPUT_NAME audd
    )
endif()

if(AUDD_BUILD_STATIC)
    add_library(audd_static STATIC $<TARGET_OBJECTS:audd_objlib>)
    target_include_directories(audd_static
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
    )
    if(TARGET CURL::libcurl)
        target_link_libraries(audd_static PUBLIC CURL::libcurl)
    else()
        target_link_libraries(audd_static PUBLIC ${CURL_LIBRARIES})
    endif()
    target_link_libraries(audd_static PUBLIC ${AUDD_THREADS})
    set_target_properties(audd_static PROPERTIES OUTPUT_NAME audd)
    if(AUDD_BUILD_SHARED AND WIN32)
        # audd.lib is the import library of audd.dll.
        set_target_properties(audd_static PROPERTIES OUTPUT_NAME audd_static)
    endif()
    if(NOT AUDD_BUILD_SHARED)
        # Projects link to `audd`, whichever library it is.
        add_library(audd ALIAS audd_static)
    endif()
endif()

# --- Examples --------------------------------------------------------------
if(AUDD_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# --- Tests -----------------------------------------------------------------
if(AUDD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# --- Install rules ---------------------------------------------------------
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(AUDD_BUILD_SHARED)
    install(TARGETS audd
        EXPORT auddTargets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()
if(AUDD_BUILD_STATIC)
    install(TARGETS audd_static
        EXPORT auddTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )
endif()
install(FILES ${AUDD_PUBLIC_HEADERS}
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# pkg-config file for downstream consumers.
if(WIN32)
    set(AUDD_PC_THREADS "")
else()
    set(AUDD_PC_THREADS "-pthread")
endif()
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/audd.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/audd.pc"
    @ONLY
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/audd.pc"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
)
