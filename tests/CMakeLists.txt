cmake_minimum_required(VERSION 3.16)

# Unity vendor lib.
add_library(unity STATIC vendor/unity/unity.c)
target_include_directories(unity PUBLIC vendor/unity)

set(AUDD_TEST_FILES
    test_error_mapping.c
    test_url_helpers.c
    test_longpoll_category.c
    test_callback_parsing.c
    test_recognition_parsing.c
    test_scalar_coercion.c
    test_enterprise_parsing.c
    test_extras.c
    test_retry_policy.c
    test_pre_upload_classification.c
    test_post_upload_timeout.c
    test_param_dedup.c
    test_longpoll_resilience.c
    test_alloc_emulation.c
    test_enterprise_oom.c
    test_concurrency.c
    test_longpoll_events.c
    test_longpoll_http.c
    test_recognize_http.c
    test_client_close.c
    test_custom_catalog.c
    test_files.c
    test_last_error.c
    test_argument_errors.c
    test_own_cjson.c
    test_stream_history.c
)

foreach(t ${AUDD_TEST_FILES})
    get_filename_component(name ${t} NAME_WE)
    add_executable(${name} ${t})
    target_link_libraries(${name} PRIVATE audd_static unity)
    target_include_directories(${name} PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/vendor/cJSON
        ${CMAKE_SOURCE_DIR}/src
    )
    if(CURL_INCLUDE_DIRS)
        target_include_directories(${name} PRIVATE ${CURL_INCLUDE_DIRS})
    endif()
    if(WIN32)
        target_link_libraries(${name} PRIVATE ws2_32)
        target_compile_definitions(${name} PRIVATE CJSON_HIDE_SYMBOLS _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS)
    endif()
    if(MSVC)
        target_compile_options(${name} PRIVATE /utf-8)
    endif()
    target_compile_features(${name} PRIVATE c_std_99)
    target_compile_definitions(${name} PRIVATE
        AUDD_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endforeach()
