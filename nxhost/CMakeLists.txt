cmake_minimum_required(VERSION 3.10)
project(nxhost C)

# nx-next - nx на nyxvm (SELFHOST_ROADMAP.md, H3). C11 + POSIX на Linux,
# Win32 на Windows; ядро nyxvm (../nyxvm/src) - як є, без змін під ОС.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# macOS: host.h вмикає _POSIX_C_SOURCE, а в такому режимі заголовки Darwin ховають свої розширення
# (st_mtimespec, _SC_NPROCESSORS_ONLN...) - _DARWIN_C_SOURCE повертає повний набір
if(APPLE)
  add_compile_definitions(_DARWIN_C_SOURCE)
endif()

set(NYXVM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../nyxvm)
# Господар бачить лише C API (nyxvm/include/nyxvm.h), тож VM можна підмінити:
# -DNYXVM_NX_LIB=.../libnyxvm-nx.a - nyxvm на Nyx (nyxvm-nx/build_lib.sh, H6)
# замість C nyxvm (nyxvm/src/*.c).
set(NYXVM_NX_LIB "" CACHE FILEPATH "libnyxvm-nx.a замість nyxvm/src (H6)")
if(NYXVM_NX_LIB)
  add_library(nyxvm_core STATIC IMPORTED)
  set_target_properties(nyxvm_core PROPERTIES IMPORTED_LOCATION ${NYXVM_NX_LIB}
    INTERFACE_INCLUDE_DIRECTORIES ${NYXVM_DIR}/include)
else()
  file(GLOB NYXVM_SOURCES ${NYXVM_DIR}/src/*.c)
  add_library(nyxvm_core STATIC ${NYXVM_SOURCES})
  target_include_directories(nyxvm_core PUBLIC ${NYXVM_DIR}/include)
endif()

set(NXHOST_SOURCES main.c util.c fs.c os.c time.c proc.c crypto.c concurrency.c db.c zip.c tar.c deflate.c db_zip_io.c net.c net_tls.c net_http.c net_ws.c sandbox.c)
# regex.c - окремий модуль (сумісний з .NET у вжитому підмножині); поки
# його нема, nx-next збирається без regex* (NXH_NO_REGEX)
option(NXH_REGEX "regex* (nxhost/regex.c)" ON)
if(NXH_REGEX AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/regex.c)
  list(APPEND NXHOST_SOURCES regex.c)
  set(NXH_HAVE_REGEX ON)
endif()
add_executable(nx-next ${NXHOST_SOURCES})
target_link_libraries(nx-next PRIVATE nyxvm_core)
# версія для `nx --version` і update-self: реліз передає номер з тегу (-DNX_VERSION=2.0.0-beta)
set(NX_VERSION "" CACHE STRING "номер версії nx (без v); порожньо - 2.0.0-dev")
if(NX_VERSION)
  target_compile_definitions(nx-next PRIVATE NXH_VERSION_NUM="${NX_VERSION}")
endif()
if(NOT NXH_HAVE_REGEX)
  target_compile_definitions(nx-next PRIVATE NXH_NO_REGEX)
endif()

if(MSVC)
  if(NOT NYXVM_NX_LIB)
    target_compile_options(nyxvm_core PRIVATE /W4 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
  endif()
  target_compile_options(nx-next PRIVATE /W4 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
  target_link_libraries(nx-next PRIVATE bcrypt psapi ws2_32 secur32 crypt32)
elseif(WIN32)
  # MinGW: wmain - через -municode
  if(NOT NYXVM_NX_LIB)
    target_compile_options(nyxvm_core PRIVATE -Wall -Wextra)
  endif()
  target_compile_options(nx-next PRIVATE -Wall -Wextra)
  target_link_options(nx-next PRIVATE -municode)
  target_link_libraries(nx-next PRIVATE bcrypt psapi ws2_32 secur32 crypt32 m)
else()
  if(NOT NYXVM_NX_LIB)
    target_compile_options(nyxvm_core PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  target_compile_options(nx-next PRIVATE -Wall -Wextra -Wpedantic)
  find_package(Threads REQUIRED)
  target_link_libraries(nx-next PRIVATE Threads::Threads m ${CMAKE_DL_LIBS})
endif()

# Стандартна бібліотека поруч із бінарником (lib/*.nx, як у збірці C#-nx):
# import "postgres" тощо шукаються в ній, решта - вшиті в nyxvm.
file(GLOB NX_STDLIB ${CMAKE_CURRENT_SOURCE_DIR}/../lib/*.nx)
add_custom_command(TARGET nx-next POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:nx-next>/lib
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NX_STDLIB} $<TARGET_FILE_DIR:nx-next>/lib)
