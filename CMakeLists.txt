cmake_minimum_required(VERSION 3.20)

project(Kestrel
    VERSION 0.1.0
    DESCRIPTION "Windows native C++20 local search engine"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KESTREL_BUILD_TESTS "Build Kestrel unit tests" ON)

# --- SQLite3 amalgamation (with FTS5 enabled) ---
include(FetchContent)
FetchContent_Declare(
    sqlite3
    URL https://www.sqlite.org/2025/sqlite-amalgamation-3490100.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(sqlite3)

add_library(sqlite3 STATIC
    ${sqlite3_SOURCE_DIR}/sqlite3.c
)
target_include_directories(sqlite3
    PUBLIC
        ${sqlite3_SOURCE_DIR}
)
target_compile_definitions(sqlite3
    PRIVATE
        SQLITE_ENABLE_FTS5
        SQLITE_THREADSAFE=1
        SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
)

# --- Core static library ---
add_library(kestrel_core STATIC
    src/core/index_store.cpp
    src/core/indexer.cpp
    src/core/path_filter.cpp
    src/core/tokenizer.cpp
    src/core/version.cpp
)
target_include_directories(kestrel_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(kestrel_core
    PRIVATE
        sqlite3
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
        tests/index_store_test.cpp
        tests/indexer_test.cpp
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
