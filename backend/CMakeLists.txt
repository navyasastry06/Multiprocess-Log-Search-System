cmake_minimum_required(VERSION 3.16)
project(log_search_system LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-Wall -Wextra -Wpedantic)

# Locate PostgreSQL libpq (standard FindPostgreSQL with pg_config fallback for MSYS2/Windows)
find_package(PostgreSQL QUIET)
if(NOT PostgreSQL_FOUND)
  find_program(PG_CONFIG_EXECUTABLE pg_config HINTS "C:/msys64/ucrt64/bin")
  if(PG_CONFIG_EXECUTABLE)
    execute_process(COMMAND "${PG_CONFIG_EXECUTABLE}" --includedir
                    OUTPUT_VARIABLE PG_CONFIG_INCLUDEDIR
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
    execute_process(COMMAND "${PG_CONFIG_EXECUTABLE}" --libdir
                    OUTPUT_VARIABLE PG_CONFIG_LIBDIR
                    OUTPUT_STRIP_TRAILING_WHITESPACE)
  endif()
  find_path(LIBPQ_INCLUDE_DIR NAMES libpq-fe.h
            HINTS "${PG_CONFIG_INCLUDEDIR}" "C:/msys64/ucrt64/include")
  find_library(LIBPQ_LIBRARY NAMES pq libpq
               HINTS "${PG_CONFIG_LIBDIR}" "C:/msys64/ucrt64/lib")
  if(NOT LIBPQ_INCLUDE_DIR OR NOT LIBPQ_LIBRARY)
    message(FATAL_ERROR "PostgreSQL libpq (libpq-fe.h and libpq) not found. Install PostgreSQL client headers/libraries or ensure pg_config is on PATH.")
  endif()
  set(LOGSEARCH_PG_INCLUDES "${LIBPQ_INCLUDE_DIR}")
  set(LOGSEARCH_PG_LIBS "${LIBPQ_LIBRARY}")
else()
  set(LOGSEARCH_PG_INCLUDES ${PostgreSQL_INCLUDE_DIRS})
  set(LOGSEARCH_PG_LIBS PostgreSQL::PostgreSQL)
endif()

find_package(OpenSSL QUIET)
if(NOT OpenSSL_FOUND AND WIN32)
  set(OPENSSL_ROOT_DIR "C:/msys64/ucrt64")
  find_package(OpenSSL REQUIRED)
elseif(NOT OpenSSL_FOUND)
  find_package(OpenSSL REQUIRED)
endif()

add_executable(logsearch
    src/main.cpp src/common.cpp src/db.cpp src/e1_ingestion.cpp
    src/e2_index.cpp src/e3_query.cpp src/e4_http.cpp src/e4_security.cpp src/e5_recovery.cpp)
target_include_directories(logsearch PRIVATE include ${LOGSEARCH_PG_INCLUDES})
target_link_libraries(logsearch PRIVATE ${LOGSEARCH_PG_LIBS} OpenSSL::Crypto)
if(WIN32)
  target_link_libraries(logsearch PRIVATE ws2_32)
elseif(UNIX)
  target_link_libraries(logsearch PRIVATE pthread)
endif()

enable_testing()
add_executable(unit_tests
    tests/unit_tests.cpp src/common.cpp src/db.cpp src/e1_ingestion.cpp
    src/e2_index.cpp src/e3_query.cpp src/e4_http.cpp src/e4_security.cpp src/e5_recovery.cpp)
target_include_directories(unit_tests PRIVATE include ${LOGSEARCH_PG_INCLUDES})
target_link_libraries(unit_tests PRIVATE ${LOGSEARCH_PG_LIBS} OpenSSL::Crypto)
if(WIN32)
  target_link_libraries(unit_tests PRIVATE ws2_32)
elseif(UNIX)
  target_link_libraries(unit_tests PRIVATE pthread)
endif()
add_test(NAME unit_tests COMMAND unit_tests)
