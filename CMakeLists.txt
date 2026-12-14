cmake_minimum_required(VERSION 3.16)

project(file VERSION 5.47 LANGUAGES C)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(BUILD_SHARED_LIBS "Build libmagic as a shared library" OFF)
option(FILE_ENABLE_ZLIB  "Built-in gzip/zlib decompression (needs zlib)" ON)
option(FILE_ENABLE_BZLIB "Built-in bzip2 decompression (needs bzip2)"   ON)
option(FILE_ENABLE_XZLIB "Built-in xz/lzma decompression (needs liblzma)" ON)
option(FILE_ENABLE_ZSTD  "Built-in zstd decompression (needs zstd)"     ON)
option(FILE_BUILD_TESTS  "Build the upstream test driver and register ctest tests" ON)

include(CheckIncludeFile)
include(CheckFunctionExists)
include(CheckSymbolExists)
include(CheckStructHasMember)
include(CheckTypeSize)
include(CheckCSourceCompiles)
include(GNUInstallDirs)

set(SRC ${CMAKE_CURRENT_SOURCE_DIR}/src)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})

# ---------------------------------------------------------------------------
# Platform layer
# ---------------------------------------------------------------------------
set(FILE_DEFS HAVE_CONFIG_H)
set(FILE_INCLUDES ${GEN} ${SRC})
set(FILE_PLATFORM_LIBS "")

if(MSVC)
  # Native MSVC: POSIX shims live in win32/ and are force-included.
  list(APPEND FILE_INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/win32)
  list(APPEND FILE_DEFS WIN32 _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE
       WIN32_LEAN_AND_MEAN NOMINMAX)
  set(FILE_COMPILE_OPTS /FI${CMAKE_CURRENT_SOURCE_DIR}/win32/compat.h
      /utf-8 /W3 /wd4244 /wd4267 /wd4018 /wd4996)
  list(APPEND FILE_PLATFORM_LIBS shlwapi)
  set(CMAKE_REQUIRED_DEFINITIONS -DWIN32)
elseif(WIN32)
  list(APPEND FILE_DEFS WIN32)
  list(APPEND FILE_PLATFORM_LIBS shlwapi)
  set(FILE_COMPILE_OPTS -Wall)
else()
  list(APPEND FILE_DEFS _GNU_SOURCE)
  set(CMAKE_REQUIRED_DEFINITIONS -D_GNU_SOURCE)
  set(FILE_COMPILE_OPTS -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare)
endif()

# ---------------------------------------------------------------------------
# Configuration checks (subset of configure.ac)
# ---------------------------------------------------------------------------
foreach(h stdint.h inttypes.h unistd.h fcntl.h byteswap.h spawn.h utime.h
          wchar.h wctype.h getopt.h err.h xlocale.h sys/bswap.h sys/mman.h
          sys/stat.h sys/types.h sys/utime.h sys/time.h sys/sysmacros.h
          sys/ioctl.h sys/wait.h)
  string(TOUPPER "HAVE_${h}" var)
  string(REGEX REPLACE "[/.]" "_" var "${var}")
  check_include_file(${h} ${var})
endforeach()
if(MSVC)
  set(HAVE_UNISTD_H 1)   # provided by win32/unistd.h
endif()

# Functions that only affect optional code paths.
foreach(f strndup mkstemp mkostemp utimes utime wcwidth strtof newlocale
          uselocale freelocale memmem pipe2 posix_spawnp mmap fork mbrtowc)
  string(TOUPPER "HAVE_${f}" var)
  check_function_exists(${f} ${var})
endforeach()

# Functions upstream replaces with its own src/<name>.c (AC_REPLACE_FUNCS).
set(FILE_REPLACEMENTS "")
foreach(f getopt_long asprintf vasprintf strlcpy strlcat getline ctime_r
          asctime_r localtime_r gmtime_r pread strcasestr fmtcheck dprintf)
  string(TOUPPER "HAVE_${f}" var)
  check_function_exists(${f} ${var})
  if(NOT ${var})
    list(APPEND FILE_REPLACEMENTS ${SRC}/${f}.c)
  endif()
endforeach()

check_symbol_exists(optreset "getopt.h" HAVE_DECL_OPTRESET)
check_c_source_compiles("#include <signal.h>\nint main(void){sig_t s=0;(void)s;return 0;}" HAVE_SIG_T)
check_c_source_compiles("#include <getopt.h>\nint main(void){struct option o;(void)o;return 0;}" HAVE_STRUCT_OPTION)
check_struct_has_member("struct stat" st_rdev "sys/stat.h" HAVE_STRUCT_STAT_ST_RDEV)
check_struct_has_member("struct tm" tm_gmtoff "time.h" HAVE_STRUCT_TM_TM_GMTOFF)
check_struct_has_member("struct tm" tm_zone "time.h" HAVE_STRUCT_TM_TM_ZONE)
set(HAVE_TM_ZONE ${HAVE_STRUCT_TM_TM_ZONE})
if(NOT HAVE_FORK)
  set(FILE_ZMAGIC_NOFORK 1)
endif()
if(HAVE_SYS_SYSMACROS_H)
  set(HAVE_MAJOR 1)
endif()

# ---------------------------------------------------------------------------
# Regex: POSIX <regex.h>.
#   system  - the C library's (glibc, musl, BSD libc)
#   bundled - musl's TRE-derived POSIX regex, third_party/musl-regex
#   pcre2   - PCRE2's POSIX wrapper (Perl semantics, not POSIX ERE)
#   auto    - system if there is one, else bundled
# ---------------------------------------------------------------------------
set(FILE_REGEX "auto" CACHE STRING "Regex backend: auto, system, bundled or pcre2")
set_property(CACHE FILE_REGEX PROPERTY STRINGS auto system bundled pcre2)
check_include_file(regex.h HAVE_REGEX_H)
set(FILE_REGEX_LIBS "")
set(_regex ${FILE_REGEX})
if(_regex STREQUAL "auto")
  if(HAVE_REGEX_H)
    set(_regex system)
  else()
    set(_regex bundled)
  endif()
endif()
if(_regex STREQUAL "system")
  if(NOT HAVE_REGEX_H)
    message(FATAL_ERROR "FILE_REGEX=system but there is no <regex.h>")
  endif()
  set(FILE_REGEX_BACKEND "system <regex.h>")
elseif(_regex STREQUAL "bundled")
  set(_mr ${CMAKE_CURRENT_SOURCE_DIR}/third_party/musl-regex)
  add_library(file_regex STATIC ${_mr}/regcomp.c ${_mr}/regexec.c
    ${_mr}/regerror.c ${_mr}/tre-mem.c)
  set_target_properties(file_regex PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_include_directories(file_regex PRIVATE ${_mr}/include)
  if(MSVC)
    target_compile_definitions(file_regex PRIVATE restrict=__restrict
      _CRT_SECURE_NO_WARNINGS)
    target_compile_options(file_regex PRIVATE /W3 /wd4244 /wd4267 /wd4018)
  endif()
  # Ahead of win32/ and of the system headers, so <regex.h> is this one.
  list(PREPEND FILE_INCLUDES ${_mr}/include)
  set(FILE_REGEX_LIBS file_regex)
  set(FILE_REGEX_BACKEND "bundled musl/TRE")
elseif(_regex STREQUAL "pcre2")
  find_package(PCRE2 CONFIG COMPONENTS 8BIT POSIX)
  if(TARGET PCRE2::POSIX)
    set(FILE_REGEX_LIBS PCRE2::POSIX PCRE2::8BIT)
  else()
    find_path(PCRE2POSIX_INCLUDE_DIR pcre2posix.h REQUIRED)
    find_library(PCRE2POSIX_LIBRARY NAMES pcre2-posix pcre2-posix-static REQUIRED)
    find_library(PCRE2_8_LIBRARY NAMES pcre2-8 pcre2-8-static REQUIRED)
    list(APPEND FILE_INCLUDES ${PCRE2POSIX_INCLUDE_DIR})
    set(FILE_REGEX_LIBS ${PCRE2POSIX_LIBRARY} ${PCRE2_8_LIBRARY})
  endif()
  # win32/regex.h (MSVC) and the generic shim below pick pcre2posix.h.
  list(APPEND FILE_DEFS FILE_REGEX_PCRE2)
  if(NOT MSVC)
    file(WRITE ${GEN}/pcre2/regex.h "#include <pcre2posix.h>\n")
    list(PREPEND FILE_INCLUDES ${GEN}/pcre2)
  endif()
  set(FILE_REGEX_BACKEND "PCRE2 POSIX wrapper")
else()
  message(FATAL_ERROR "FILE_REGEX must be auto, system, bundled or pcre2")
endif()

# ---------------------------------------------------------------------------
# Optional compression libraries
# ---------------------------------------------------------------------------
set(FILE_COMPRESS_LIBS "")
set(FILE_COMPRESS_SUMMARY "")
if(FILE_ENABLE_ZLIB)
  find_package(ZLIB)
  if(ZLIB_FOUND)
    set(HAVE_ZLIB_H 1)
    set(ZLIBSUPPORT 1)
    list(APPEND FILE_COMPRESS_LIBS ZLIB::ZLIB)
    list(APPEND FILE_COMPRESS_SUMMARY zlib)
  endif()
endif()
if(FILE_ENABLE_BZLIB)
  find_package(BZip2)
  if(BZIP2_FOUND)
    set(HAVE_BZLIB_H 1)
    set(BZLIBSUPPORT 1)
    list(APPEND FILE_COMPRESS_LIBS BZip2::BZip2)
    list(APPEND FILE_COMPRESS_SUMMARY bzip2)
  endif()
endif()
if(FILE_ENABLE_XZLIB)
  find_package(LibLZMA)
  if(LIBLZMA_FOUND)
    set(HAVE_LZMA_H 1)
    set(XZLIBSUPPORT 1)
    list(APPEND FILE_COMPRESS_LIBS LibLZMA::LibLZMA)
    list(APPEND FILE_COMPRESS_SUMMARY xz)
  endif()
endif()
if(FILE_ENABLE_ZSTD)
  find_package(zstd CONFIG QUIET)
  if(TARGET zstd::libzstd_static AND NOT TARGET zstd::libzstd_shared)
    set(_zstd zstd::libzstd_static)
  elseif(TARGET zstd::libzstd_shared)
    set(_zstd zstd::libzstd_shared)
  elseif(TARGET zstd::libzstd)
    set(_zstd zstd::libzstd)
  else()
    find_path(ZSTD_INCLUDE_DIR zstd.h)
    find_library(ZSTD_LIBRARY NAMES zstd zstd_static)
    if(ZSTD_INCLUDE_DIR AND ZSTD_LIBRARY)
      add_library(file_zstd UNKNOWN IMPORTED)
      set_target_properties(file_zstd PROPERTIES IMPORTED_LOCATION ${ZSTD_LIBRARY}
        INTERFACE_INCLUDE_DIRECTORIES ${ZSTD_INCLUDE_DIR})
      set(_zstd file_zstd)
    endif()
  endif()
  if(_zstd)
    set(HAVE_ZSTD_H 1)
    set(HAVE_ZSTD_ERRORS_H 1)
    set(ZSTDLIBSUPPORT 1)
    list(APPEND FILE_COMPRESS_LIBS ${_zstd})
    list(APPEND FILE_COMPRESS_SUMMARY zstd)
  endif()
endif()

# Symbol visibility: hide internals of the shared library.
# On Windows file.h would turn file_public into __declspec(dllexport), but
# magic.h declares the API without it and MSVC rejects the linkage change,
# so there the public API is exported through a .def generated from magic.h.in.
if(BUILD_SHARED_LIBS AND NOT WIN32 AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set(HAVE_VISIBILITY 1)
endif()

configure_file(cmake/config.h.cmake ${GEN}/config.h)

# magic.h: substitute X.YY with the version without dots (as src/Makefile.am)
file(READ ${SRC}/magic.h.in _magic_h)
string(REPLACE "." "" _ver_nodot "${PROJECT_VERSION}")
string(REPLACE "X.YY" "${_ver_nodot}" _magic_h "${_magic_h}")
file(GENERATE OUTPUT ${GEN}/magic.h CONTENT "${_magic_h}")

# ---------------------------------------------------------------------------
# libmagic
# ---------------------------------------------------------------------------
set(LIBMAGIC_SOURCES
  buffer.c magic.c apprentice.c softmagic.c ascmagic.c encoding.c compress.c
  is_csv.c is_json.c is_simh.c is_tar.c readelf.c print.c fsmagic.c funcs.c
  apptype.c der.c cdf.c cdf_time.c readcdf.c)
list(TRANSFORM LIBMAGIC_SOURCES PREPEND ${SRC}/)
if(MSVC)
  # lstat/readlink/stat/open over reparse points: symlinks, junctions,
  # WSL symlinks and AF_UNIX sockets.
  list(APPEND LIBMAGIC_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/win32/posix.c)
endif()
if(WIN32 AND NOT HAVE_FORK)
  # External decompressors (gzip -cd, lzip, lz4...) through CreateProcess.
  list(APPEND LIBMAGIC_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/win32/spawn.c)
endif()

# The replacement functions are compiled into their own static library so
# that both libmagic and file(1) can use them even when libmagic is shared
# and only exports its public API.
if(FILE_REPLACEMENTS)
  add_library(file_compat STATIC ${FILE_REPLACEMENTS})
  set_target_properties(file_compat PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_include_directories(file_compat PRIVATE ${FILE_INCLUDES})
  target_compile_definitions(file_compat PRIVATE ${FILE_DEFS} FILE_COMPAT_NO_VISIBILITY)
  target_compile_options(file_compat PRIVATE ${FILE_COMPILE_OPTS})
  target_link_libraries(file_compat PRIVATE ${FILE_REGEX_LIBS})
  set(FILE_COMPAT_LIB file_compat)
endif()

if(WIN32 AND BUILD_SHARED_LIBS)
  file(READ ${SRC}/magic.h.in _api)
  string(REGEX MATCHALL "magic_[a-z_]+\\(" _api "${_api}")
  list(REMOVE_DUPLICATES _api)
  set(_def "EXPORTS\n")
  foreach(fn ${_api})
    string(REPLACE "(" "" fn "${fn}")
    string(APPEND _def "  ${fn}\n")
  endforeach()
  file(WRITE ${GEN}/libmagic.def "${_def}")
  list(APPEND LIBMAGIC_SOURCES ${GEN}/libmagic.def)
endif()

add_library(magic ${LIBMAGIC_SOURCES})
target_include_directories(magic PRIVATE ${FILE_INCLUDES}
  INTERFACE $<BUILD_INTERFACE:${GEN}>)
target_compile_definitions(magic PRIVATE ${FILE_DEFS}
  MAGIC="${CMAKE_INSTALL_FULL_DATADIR}/misc/magic")
target_compile_options(magic PRIVATE ${FILE_COMPILE_OPTS})
if(WIN32 AND NOT BUILD_SHARED_LIBS)
  # magic.c otherwise defines a DllMain, which is wrong inside an .exe.
  # (The misspelling is upstream's.)
  target_compile_definitions(magic PRIVATE BUILD_AS_WINDOWS_STATIC_LIBARAY)
endif()
target_link_libraries(magic PRIVATE ${FILE_COMPAT_LIB} ${FILE_REGEX_LIBS}
  ${FILE_COMPRESS_LIBS} ${FILE_PLATFORM_LIBS})
if(NOT WIN32)
  target_link_libraries(magic PRIVATE m)
endif()
if(HAVE_VISIBILITY AND NOT WIN32)
  target_compile_options(magic PRIVATE -fvisibility=hidden)
endif()
set_target_properties(magic PROPERTIES PUBLIC_HEADER ${GEN}/magic.h)
if(MSVC)
  # Avoid "magic.lib" import library clashing with the static one.
  set_target_properties(magic PROPERTIES OUTPUT_NAME libmagic)
else()
  set_target_properties(magic PROPERTIES VERSION 1.0.0 SOVERSION 1)
endif()

# ---------------------------------------------------------------------------
# file(1)
# ---------------------------------------------------------------------------
add_executable(file ${SRC}/file.c)
target_include_directories(file PRIVATE ${FILE_INCLUDES})
target_compile_definitions(file PRIVATE ${FILE_DEFS})
target_compile_options(file PRIVATE ${FILE_COMPILE_OPTS})
target_link_libraries(file PRIVATE magic ${FILE_COMPAT_LIB} ${FILE_REGEX_LIBS}
  ${FILE_PLATFORM_LIBS})

# ---------------------------------------------------------------------------
# magic.mgc: compiled with the freshly built file -C (as magic/Makefile.am)
# ---------------------------------------------------------------------------
file(GLOB MAGIC_FRAGMENTS CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/magic/Magdir/*)
list(SORT MAGIC_FRAGMENTS)
list(PREPEND MAGIC_FRAGMENTS ${CMAKE_CURRENT_SOURCE_DIR}/magic/Header
  ${CMAKE_CURRENT_SOURCE_DIR}/magic/Localstuff)
set(MAGIC_STAGE ${CMAKE_CURRENT_BINARY_DIR}/magic)
set(MAGIC_MGC ${CMAKE_CURRENT_BINARY_DIR}/magic.mgc)
add_custom_command(
  OUTPUT ${MAGIC_MGC}
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${MAGIC_STAGE}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${MAGIC_STAGE}
  # Copy the directory, not the ~350 file names: on Windows that command
  # line passes 32 KB (CreateProcess's limit) once the checkout path is long.
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          ${CMAKE_CURRENT_SOURCE_DIR}/magic/Magdir ${MAGIC_STAGE}
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/magic/Header
          ${CMAKE_CURRENT_SOURCE_DIR}/magic/Localstuff ${MAGIC_STAGE}
  COMMAND $<TARGET_FILE:file> -C -m magic
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${MAGIC_STAGE}
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  DEPENDS file ${MAGIC_FRAGMENTS}
  COMMENT "Compiling magic.mgc with the freshly built file -C"
  VERBATIM)
add_custom_target(magic_mgc ALL DEPENDS ${MAGIC_MGC})

# Also drop a copy next to the binaries so file.exe finds it on Windows
# (magic.c looks in the module directory there).
if(WIN32)
  add_custom_command(TARGET magic_mgc POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${MAGIC_MGC}
            $<TARGET_FILE_DIR:file>/magic.mgc
    VERBATIM)
endif()

install(TARGETS magic file
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES ${MAGIC_MGC} DESTINATION ${CMAKE_INSTALL_DATADIR}/misc)
if(NOT BUILD_SHARED_LIBS)
  # A static libmagic needs these too when linked into another program.
  foreach(t file_compat file_regex)
    if(TARGET ${t})
      install(TARGETS ${t} ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    endif()
  endforeach()
endif()

# ---------------------------------------------------------------------------
# Tests: tests/*.testfile vs *.result, like tests/Makefile.am check-local
# ---------------------------------------------------------------------------
if(FILE_BUILD_TESTS)
  enable_testing()
  add_executable(file_test ${CMAKE_CURRENT_SOURCE_DIR}/tests/test.c)
  set_target_properties(file_test PROPERTIES OUTPUT_NAME test)
  target_include_directories(file_test PRIVATE ${FILE_INCLUDES})
  target_compile_definitions(file_test PRIVATE ${FILE_DEFS})
  target_compile_options(file_test PRIVATE ${FILE_COMPILE_OPTS})
  target_link_libraries(file_test PRIVATE magic ${FILE_COMPAT_LIB}
    ${FILE_REGEX_LIBS} ${FILE_PLATFORM_LIBS})

  if(WIN32)
    set(_pathsep ";")
  else()
    set(_pathsep ":")
  endif()
  file(GLOB TESTFILES ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.testfile)
  foreach(tf ${TESTFILES})
    string(REGEX REPLACE "\\.testfile$" "" t "${tf}")
    get_filename_component(name "${t}" NAME)
    file(GLOB _magics "${t}*.magic")
    if(_magics)
      list(SORT _magics)
      string(REPLACE ";" "${_pathsep}" m "${_magics}")
    else()
      set(m ${MAGIC_MGC})
    endif()
    set(f -e)
    if(EXISTS ${t}.flags)
      file(READ ${t}.flags _fl)
      string(STRIP "${_fl}" _fl)
      set(f "-e${_fl}")
    endif()
    add_test(NAME ${name} COMMAND file_test ${f} ${tf} ${t}.result)
    # ENVIRONMENT is ';'-separated: escape the Windows path separator.
    string(REPLACE ";" "\\;" m_env "${m}")
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "TZ=UTC;MAGIC=${m_env}")
  endforeach()

  # Port tests: external decompressors (fork/posix_spawn on POSIX,
  # CreateProcess on Windows). A .Z file is always handed to `gzip -cd',
  # there is no built-in decompressor for it. Through magic_file() the child
  # reads the file itself; through magic_buffer() it is fed by a pipe.
  find_program(FILE_GZIP_PROGRAM gzip)
  # (A POSIX build without fork has no external decompressors at all.)
  if(FILE_GZIP_PROGRAM AND (HAVE_FORK OR WIN32))
    get_filename_component(_gzdir "${FILE_GZIP_PROGRAM}" DIRECTORY)
    set(_zfix ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/words.txt.Z)
    add_executable(file_zbuffer ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/zbuffer.c)
    target_include_directories(file_zbuffer PRIVATE ${FILE_INCLUDES})
    target_compile_definitions(file_zbuffer PRIVATE ${FILE_DEFS})
    target_compile_options(file_zbuffer PRIVATE ${FILE_COMPILE_OPTS})
    target_link_libraries(file_zbuffer PRIVATE magic ${FILE_COMPAT_LIB}
      ${FILE_REGEX_LIBS} ${FILE_PLATFORM_LIBS})
    add_test(NAME port_zmagic_external_file
             COMMAND file -z -b -m ${MAGIC_MGC} ${_zfix})
    add_test(NAME port_zmagic_external_buffer COMMAND file_zbuffer ${_zfix})
    foreach(t port_zmagic_external_file port_zmagic_external_buffer)
      set_tests_properties(${t} PROPERTIES
        PASS_REGULAR_EXPRESSION "ASCII text \\(compress'd data"
        ENVIRONMENT "MAGIC=${MAGIC_MGC}"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${_gzdir}")
    endforeach()
  else()
    message(STATUS "external decompression tests skipped (no gzip or no fork)")
  endif()

  # Port tests: POSIX ERE semantics of the regex backend, and one magic
  # entry where they show (a SAM file with no optional fields is not SAM to
  # upstream's ^[!-?A-~]{1,255}(\t[^\t]+){11}). PCRE2 fails both.
  add_executable(file_regex_posix ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/regex_posix.c)
  target_include_directories(file_regex_posix PRIVATE ${FILE_INCLUDES})
  target_compile_definitions(file_regex_posix PRIVATE ${FILE_DEFS})
  target_compile_options(file_regex_posix PRIVATE ${FILE_COMPILE_OPTS})
  target_link_libraries(file_regex_posix PRIVATE ${FILE_COMPAT_LIB}
    ${FILE_REGEX_LIBS} ${FILE_PLATFORM_LIBS})
  add_test(NAME port_regex_posix COMMAND file_regex_posix)
  add_test(NAME port_regex_sam_11_columns COMMAND file -b -m ${MAGIC_MGC}
           ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/sam-11-columns.sam)
  set_tests_properties(port_regex_sam_11_columns PROPERTIES
    PASS_REGULAR_EXPRESSION "^ASCII text"
    FAIL_REGULAR_EXPRESSION "SAM")
  if(_regex STREQUAL "pcre2")
    # Known: PCRE is not POSIX ERE. Kept as a reminder, expected to fail.
    set_tests_properties(port_regex_posix port_regex_sam_11_columns
      PROPERTIES WILL_FAIL TRUE)
  endif()

  # Port tests: output formatting. On Windows a tab in a description used
  # to be printed raw (MSVC isprint('\t') is true outside the C locale) and
  # size_t counts came out as "(320u)" (PRIu64 plus an appended "u").
  add_test(NAME port_output_escapes_tab COMMAND file -b -m ${MAGIC_MGC}
           ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/magic-fragment.txt)
  set_tests_properties(port_output_escapes_tab PROPERTIES
    PASS_REGULAR_EXPRESSION "\\\\011string\\\\011EXAMPLE"
    FAIL_REGULAR_EXPRESSION "\t")
  add_test(NAME port_output_size_t_format COMMAND file -b -m ${MAGIC_MGC}
           ${CMAKE_CURRENT_SOURCE_DIR}/tests/port/long-line.txt)
  set_tests_properties(port_output_size_t_format PROPERTIES
    PASS_REGULAR_EXPRESSION "with very long lines \\(320\\)")
endif()

message(STATUS "file ${PROJECT_VERSION}: regex = ${FILE_REGEX_BACKEND}; "
               "built-in decompression = ${FILE_COMPRESS_SUMMARY}; "
               "replacement functions = ${FILE_REPLACEMENTS}")
