cmake_minimum_required(VERSION 3.20)

project(Kestrel
    VERSION 0.1.0
    DESCRIPTION "Windows native C++20 local search engine"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KESTREL_BUILD_TESTS "Build Kestrel unit tests" ON)

# --- Core static library ---
add_library(kestrel_core STATIC
    src/core/path_filter.cpp
    src/core/tokenizer.cpp
    src/core/version.cpp
)
target_include_directories(kestrel_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_definitions(kestrel_core
    PRIVATE
        KESTREL_VERSION="${PROJECT_VERSION}"
)
target_compile_options(kestrel_core
    PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)

# --- CLI executable ---
add_executable(kestrel
    src/cli/main.cpp
)
target_link_libraries(kestrel
    PRIVATE
        kestrel_core
)
target_compile_options(kestrel
    PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
)

# --- Tests (GoogleTest) ---
if(KESTREL_BUILD_TESTS)
    include(FetchContent)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.16.0.zip
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(googletest)

    enable_testing()

    add_executable(kestrel_tests
        tests/path_filter_test.cpp
        tests/smoke_test.cpp
        tests/tokenizer_test.cpp
    )
    target_link_libraries(kestrel_tests
        PRIVATE
            kestrel_core
            GTest::gtest_main
    )
    target_compile_options(kestrel_tests
        PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/W4 /utf-8>
            $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )

    include(GoogleTest)
    gtest_discover_tests(kestrel_tests)
endif()
