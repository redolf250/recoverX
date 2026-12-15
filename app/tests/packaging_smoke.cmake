# Packaging regression test (M8): installs the app to an isolated prefix and runs the *installed*
# binary with a clean PATH (no build tree, no MSYS2/dev tools), the way an end user's machine would.
# This is deliberately separate from the ui_smoke_* tests, which exercise RecoverX.exe from the
# build tree and never touch the embedded-QML-resource path a packaged release actually uses -
# every bug found while first building this packaging (missing QML modules, a DLL/exe directory
# split that the Windows loader does not bridge, a QML resource import-path policy mismatch) was
# invisible to those build-tree tests and only showed up by testing a real install like this one.
# usage: cmake -DBUILD_DIR=<...> -DPREFIX=<...> -DIMAGE=<demo.img> -P packaging_smoke.cmake
file(REMOVE_RECURSE "${PREFIX}")
execute_process(
  COMMAND ${CMAKE_COMMAND} --install "${BUILD_DIR}" --prefix "${PREFIX}"
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "cmake --install failed (${rc}):\n${out}\n${err}")
endif()

set(_exe "${PREFIX}/bin/RecoverX.exe")
if(NOT EXISTS "${_exe}")
  message(FATAL_ERROR "installed RecoverX.exe not found at ${_exe}")
endif()

set(ENV{PATH} "C:\\Windows\\system32;C:\\Windows")   # simulate a machine with none of our dev tools
set(ENV{QT_QPA_PLATFORM} offscreen)
set(ENV{QT_FORCE_STDERR_LOGGING} 1)
set(ENV{RECOVERX_SETTINGS_FILE} "${PREFIX}/bin/settings.ini")
set(ENV{RECOVERX_DB} "${PREFIX}/bin/sessions.db")
set(_out_png "${PREFIX}/bin/packaging_smoke.png")
file(REMOVE "${_out_png}")

execute_process(
  COMMAND "${_exe}" --screenshot "${_out_png}" --image "${IMAGE}" --scan --select-all --page 4
  RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 60)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "installed RecoverX.exe exited with ${rc} when run standalone:\n${out}\n${err}")
endif()
set(_all "${out}\n${err}")
if(_all MATCHES "TypeError|ReferenceError|is not a type|contains no type named|Cannot assign|unavailable|could not load the Qt platform plugin|DLL_NOT_FOUND")
  message(FATAL_ERROR "installed RecoverX.exe reported problems when run standalone:\n${_all}")
endif()
if(NOT EXISTS "${_out_png}")
  message(FATAL_ERROR "installed RecoverX.exe produced no screenshot")
endif()
file(SIZE "${_out_png}" _sz)
if(_sz LESS 15000)
  message(FATAL_ERROR "installed RecoverX.exe's screenshot looks blank (${_sz} bytes)")
endif()

# rxcli.exe must also run standalone
set(_cli "${PREFIX}/bin/rxcli.exe")
if(NOT EXISTS "${_cli}")
  message(FATAL_ERROR "installed rxcli.exe not found at ${_cli}")
endif()
execute_process(COMMAND "${_cli}" scan --image "${IMAGE}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "installed rxcli.exe exited with ${rc} standalone:\n${out}\n${err}")
endif()

message(STATUS "ok (installed app and CLI both run standalone, screenshot ${_sz} bytes)")
