# recoverx_core: engine library. MUST NOT depend on Qt (SRS 4.2).
file(GLOB RX_CORE_SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(recoverx_core STATIC ${RX_CORE_SOURCES})
target_include_directories(recoverx_core PUBLIC include)
find_package(SQLite3)
if(SQLite3_FOUND)
  target_link_libraries(recoverx_core PUBLIC SQLite::SQLite3)
  target_compile_definitions(recoverx_core PUBLIC RX_HAVE_SQLITE=1)
endif()
