# Local, source-only codec bundle for the private portable build.
if(NOT SR_FILES_ONLY OR WIN32)
  message(FATAL_ERROR "The offline kit requires a portable SR_FILES_ONLY build.")
endif()
set(_bundle "${CMAKE_CURRENT_SOURCE_DIR}/offline")
foreach(option BUILD_SHARED_LIBS ENABLE_TEST ENABLE_INSTALL ENABLE_WERROR ENABLE_OPENSSL
    ENABLE_LIBB2 ENABLE_LZ4 ENABLE_LZMA ENABLE_ZSTD ENABLE_BZip2 ENABLE_LIBXML2
    ENABLE_EXPAT ENABLE_PCREPOSIX ENABLE_PCRE2POSIX ENABLE_TAR ENABLE_CPIO
    ENABLE_CAT ENABLE_UNZIP ENABLE_XATTR ENABLE_ACL)
  set(${option} OFF CACHE BOOL "Private static library" FORCE)
endforeach()
set(ENABLE_ZLIB ON CACHE BOOL "ZIP support" FORCE)
find_package(ZLIB REQUIRED)
add_subdirectory("${_bundle}/libarchive" codecs/archive EXCLUDE_FROM_ALL)
add_library(LibArchive::LibArchive ALIAS archive_static)
set(LibArchive_FOUND TRUE)

set(_source "${_bundle}/ancient/src")
file(GLOB _files CONFIGURE_DEPENDS "${_source}/*.cpp" "${_source}/common/*.cpp")
add_library(sr_ancient STATIC ${_files})
target_include_directories(sr_ancient PRIVATE "${_source}" "${_bundle}/ancient/api/ancient")
set(ANCIENT_INCLUDE "${_bundle}/ancient/api")
set(ANCIENT_LIBRARY sr_ancient)
