# recoverx_core: engine library. MUST NOT depend on Qt (SRS 4.2).
file(GLOB RX_CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(recoverx_core STATIC ${RX_CORE_SOURCES})
target_include_directories(recoverx_core PUBLIC include)

# Single source of truth for the version string (see version.hpp.in) - the top-level project()
# version is the only place this is ever hand-edited.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/include/recoverx/version.hpp.in
               ${CMAKE_CURRENT_BINARY_DIR}/include/recoverx/version.hpp @ONLY)
target_include_directories(recoverx_core PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/include)
find_package(SQLite3)
if(SQLite3_FOUND)
  if(TARGET SQLite3::SQLite3)
    target_link_libraries(recoverx_core PUBLIC SQLite3::SQLite3)
  else()
    target_link_libraries(recoverx_core PUBLIC SQLite::SQLite3)
  endif()
  target_compile_definitions(recoverx_core PUBLIC RX_HAVE_SQLITE=1)
endif()

# Encrypted-volume unlock (FR-ENC-001..003) needs a vetted crypto backend; detection-only works without it.
find_package(OpenSSL QUIET)
if(OpenSSL_FOUND)
  target_link_libraries(recoverx_core PUBLIC OpenSSL::Crypto)
  target_compile_definitions(recoverx_core PUBLIC RX_HAVE_OPENSSL=1)
endif()
