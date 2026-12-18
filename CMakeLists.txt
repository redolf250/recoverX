cmake_minimum_required(VERSION 3.21)
project(RecoverX VERSION 0.8.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RX_BUILD_TESTS "Build unit/integration tests" ON)
option(RX_BUILD_GUI   "Build the Qt 6 / QML application" ON)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wno-sign-conversion)
elseif(MSVC)
  add_compile_options(/W4 /permissive-)
endif()

# Hardening (M8): parsers in this project read untrusted media/network/on-disk data by design
# (SRS 4.2, 9.2), so these are defense-in-depth, not a substitute for the bounds checks in the code.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-fstack-protector-strong -Wformat -Wformat-security -D_GLIBCXX_ASSERTIONS)
  if(CMAKE_BUILD_TYPE MATCHES "Release|RelWithDebInfo|MinSizeRel")
    add_compile_options(-D_FORTIFY_SOURCE=2)   # only meaningful with optimization enabled
  endif()
  if(WIN32)
    add_link_options(-Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va)   # ASLR + DEP
    # Note: deliberately NOT linking libgcc/libstdc++/libwinpthread statically. Qt's own prebuilt
    # DLLs (built by MSYS2's MinGW toolchain, not by us) need the dynamic versions of these
    # regardless, so the package must bundle them anyway (see app/CMakeLists.txt) - statically
    # linking them into our own executables as well would just put two copies of the C++ runtime
    # in one process for no benefit.
  else()
    add_link_options(-Wl,-z,relro -Wl,-z,now -pie)
  endif()
elseif(MSVC)
  add_compile_options(/guard:cf /sdl)
  add_link_options(/DYNAMICBASE /NXCOMPAT /GUARD:CF)
endif()

add_subdirectory(core)
add_subdirectory(cli)
if(RX_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
if(RX_BUILD_GUI)
  add_subdirectory(app)
endif()

# ---- Packaging (M8) ----
# No LICENSE file exists yet for this project's own code (see docs/RELEASE_CHECKLIST.md): that is a
# decision for the project owner, not one this build silently makes, so no license page is shown.
install(FILES README.md THIRD_PARTY_NOTICES.md DESTINATION .)
set(CPACK_PACKAGE_NAME "RecoverX")
set(CPACK_PACKAGE_VENDOR "RecoverX Project")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Advanced digital forensics & data recovery platform")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "RecoverX")
set(CPACK_PACKAGE_EXECUTABLES "RecoverX" "RecoverX")
if(WIN32)
  set(CPACK_GENERATOR "ZIP;NSIS")
  set(CPACK_NSIS_DISPLAY_NAME "RecoverX")
  set(CPACK_NSIS_PACKAGE_NAME "RecoverX")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_NSIS_MODIFY_PATH OFF)   # a recovery/forensic tool should not alter the system PATH silently
else()
  set(CPACK_GENERATOR "TGZ")        # untested on this (Windows-only) build machine; see docs/SRS_ERRATA.md E-3
endif()
include(CPack)
