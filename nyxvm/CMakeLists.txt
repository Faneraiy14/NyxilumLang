cmake_minimum_required(VERSION 3.10)
project(nyxvm C)

# Чистий C11, лише стандартна бібліотека (GCC, Clang, MSVC).
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(nyxvm STATIC src/api.c src/gc.c src/value.c src/load.c src/vm.c src/builtins.c)
target_include_directories(nyxvm PUBLIC include)

if(MSVC)
  target_compile_options(nyxvm PRIVATE /W4 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(nyxvm PRIVATE -Wall -Wextra -Wpedantic)
  target_link_libraries(nyxvm PUBLIC m)
endif()

add_executable(nyxvm-cli tools/nyxvm_main.c)
set_target_properties(nyxvm-cli PROPERTIES OUTPUT_NAME nyxvm)
target_link_libraries(nyxvm-cli PRIVATE nyxvm)
if(MSVC)
  target_compile_options(nyxvm-cli PRIVATE /utf-8 /D_CRT_SECURE_NO_WARNINGS)
endif()

# Тест C API (tests/nyxvm/api/run_api_test.sh, CI)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../tests/nyxvm/api/api_test.c)
  add_executable(nyxvm-api-test ../tests/nyxvm/api/api_test.c)
  target_link_libraries(nyxvm-api-test PRIVATE nyxvm)
  if(MSVC)
    target_compile_options(nyxvm-api-test PRIVATE /utf-8 /D_CRT_SECURE_NO_WARNINGS)
  endif()
endif()
