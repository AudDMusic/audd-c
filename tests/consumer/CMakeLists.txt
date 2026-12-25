# A project that uses the SDK, as the README describes it. To try this folder:
#   -DFETCHCONTENT_SOURCE_DIR_AUDD=<this repository>
cmake_minimum_required(VERSION 3.16)
project(consumer LANGUAGES C)

add_executable(consumer main.c)

include(FetchContent)
FetchContent_Declare(audd
    GIT_REPOSITORY https://github.com/AudDMusic/audd-c.git
    GIT_TAG        main
)
FetchContent_MakeAvailable(audd)
target_link_libraries(consumer PRIVATE audd)
