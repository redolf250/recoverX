find_package(Qt6 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent Test)
if(NOT Qt6_FOUND)
  message(WARNING "Qt 6 not found: skipping the RecoverX desktop application (engine and CLI are unaffected)")
  return()
endif()
# REQUIRES 6.5 opts into QTP0001 (NEW): our own RecoverX QML module's compiled-in resources live
# under the standard :/qt/qml/RecoverX/ prefix, which IS on QQmlEngine's default import path.
# Without this, they sit under qrc:/RecoverX/ instead, which is not - confirmed by inspection: a
# packaged release build failed with "Module 'RecoverX' contains no type named 'Main'" even though
# every file was genuinely present in the binary's resources (this never showed up in the build
# tree, where the app loads Main.qml straight off disk instead of from its own compiled resources).
qt_standard_project_setup(REQUIRES 6.5)

set(RX_APP_SOURCES src/main.cpp src/backend.cpp src/backend.h src/models.cpp src/models.h)

# Embeds the app icon into the .exe itself (taskbar, Alt-Tab, Explorer); the title-bar icon is set
# separately at runtime from the same artwork via ApplicationWindow's `icon.source` in Main.qml.
if(WIN32)
  enable_language(RC)
  list(APPEND RX_APP_SOURCES assets/recoverx.rc)
endif()

qt_add_executable(recoverx_app WIN32 ${RX_APP_SOURCES})
set_target_properties(recoverx_app PROPERTIES OUTPUT_NAME RecoverX)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(recoverx_app
  URI RecoverX
  VERSION 1.0
  QML_FILES
    qml/Main.qml qml/Theme.qml
    qml/components/AppCheckBox.qml qml/components/AppComboBox.qml qml/components/AppSwitch.qml qml/components/AppSpinBox.qml
    qml/components/Card.qml qml/components/PrimaryButton.qml qml/components/SecondaryButton.qml
    qml/components/Chip.qml qml/components/SectionTitle.qml qml/components/NavButton.qml
    qml/components/InfoRow.qml qml/components/ProgressPanel.qml qml/components/WarningBox.qml
    qml/pages/OverviewPage.qml qml/pages/DevicesPage.qml qml/pages/NewRecoveryPage.qml
    qml/pages/AcquisitionPage.qml qml/pages/ResultsPage.qml qml/pages/HexPage.qml qml/pages/InvestigationsPage.qml qml/pages/ReportsPage.qml qml/pages/SettingsPage.qml
  RESOURCES
    assets/recoverx.png
)
target_link_libraries(recoverx_app PRIVATE recoverx_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent)
target_include_directories(recoverx_app PRIVATE src)

# Packaging (M8): install the app, then let Qt's own deploy-script generator bundle the Qt runtime
# (DLLs, QML modules, platform plugins) next to it - this is the supported, version-matched way to
# do it (manually copying DLLs drifts out of sync with the Qt version actually linked).
# RecoverX.exe and its DLLs both go to "bin": windeployqt's own default already places runtime
# dependencies it discovers (libcrypto, libsqlite3) in "bin" regardless of what the exe's own
# install() destination is, and fighting that assumption (installing the exe to the package root
# instead) left some DLLs beside the exe and others in "bin" - a split the Windows loader does not
# bridge, since it resolves an exe's static imports in the exe's own directory only. Confirmed by
# inspection: that split produced a package that failed at process creation with
# STATUS_DLL_NOT_FOUND despite every DLL being present somewhere in the package.
install(TARGETS recoverx_app RUNTIME DESTINATION bin)
if(COMMAND qt_generate_deploy_app_script)
  # NO_TRANSLATIONS: this MSYS2 Qt6 package does not ship translations/catalogs.json, so without
  # this flag windeployqt aborts partway through.
  # DEPLOY_TOOL_OPTIONS --qmldir: our QML is compiled into RecoverX.exe's own Qt resources (there
  # is no loose .qml tree next to the binary at deploy time), so windeployqt's import scanner has
  # nothing to scan without being pointed at the QML *source* tree explicitly. Confirmed by
  # inspection: without --qmldir, windeployqt printed "Creating share\qt6\qml..." and deployed
  # nothing into it - a package with RecoverX.exe present but silently missing every QtQuick/
  # QtQuick.Controls runtime module it needs, which would fail to start.
  qt_generate_deploy_app_script(
    TARGET recoverx_app
    OUTPUT_SCRIPT RX_DEPLOY_SCRIPT
    NO_UNSUPPORTED_PLATFORM_ERROR
    NO_TRANSLATIONS
    DEPLOY_TOOL_OPTIONS --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
  )
  install(SCRIPT ${RX_DEPLOY_SCRIPT})
else()
  message(WARNING "qt_generate_deploy_app_script unavailable (needs Qt 6.3+): packaged app will not bundle Qt DLLs automatically")
endif()

# windeployqt only knows how to bundle *MSVC* compiler-runtime DLLs. This Qt build is MinGW/UCRT
# (MSYS2), so Qt's own prebuilt DLLs (not something our own link flags can affect) still depend on
# libgcc_s_seh/libstdc++/libwinpthread at runtime. Confirmed by inspection: without bundling these
# three files, a packaged build extracted to a machine with no MSYS2 on PATH failed to start with
# STATUS_DLL_NOT_FOUND even though windeployqt reported success and every Qt/app DLL it does know
# about was present.
get_filename_component(RX_MINGW_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
foreach(_rx_rt_dll libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
  if(EXISTS "${RX_MINGW_BIN_DIR}/${_rx_rt_dll}")
    install(FILES "${RX_MINGW_BIN_DIR}/${_rx_rt_dll}" DESTINATION bin)
  endif()
endforeach()

# windeployqt only bundles the platform plugin the app statically needs ("windows"). The offscreen
# QPA platform (used by --screenshot for headless UI verification, and by CI) is a separate plugin
# it has no reason to include on its own, so the package would otherwise work for an end user
# double-clicking RecoverX.exe but fail ("could not load the Qt platform plugin offscreen") for
# headless verification of that same package.
get_filename_component(RX_QT_PLUGIN_DIR "${RX_MINGW_BIN_DIR}/../share/qt6/plugins" ABSOLUTE)
if(EXISTS "${RX_QT_PLUGIN_DIR}/platforms/qoffscreen.dll")
  install(FILES "${RX_QT_PLUGIN_DIR}/platforms/qoffscreen.dll" DESTINATION share/qt6/plugins/platforms)
endif()

# Headless tests of the backend and models (no window needed)
if(RX_BUILD_TESTS AND TARGET Qt6::Test)
  qt_add_executable(app_tests tests/test_backend.cpp src/backend.cpp src/backend.h src/models.cpp src/models.h)
  target_link_libraries(app_tests PRIVATE recoverx_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Concurrent Qt6::Test)
  target_include_directories(app_tests PRIVATE src ${CMAKE_SOURCE_DIR}/tests)
  target_compile_options(app_tests PRIVATE -Wno-conversion)
  add_test(NAME app_tests COMMAND app_tests)
  set_tests_properties(app_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Headless UI smoke tests: every page renders without QML errors (and produces a non-blank frame)
if(RX_BUILD_TESTS)
  set(RX_DEMO_IMG ${CMAKE_BINARY_DIR}/ui_demo.img)
  add_test(NAME ui_make_demo COMMAND rx_make_demo ${RX_DEMO_IMG})
  set_tests_properties(ui_make_demo PROPERTIES FIXTURES_SETUP rx_demo)
  set(_pages "overview:--page 0" "devices:--page 1" "wizard_source:--page 2 --step 0" "wizard_methods:--page 2 --step 1"
             "wizard_start:--page 2 --step 2" "acquisition:--page 3" "results:--page 4 --scan --select-all"
             "results_light:--page 4 --scan --light" "hex:--page 5" "investigations:--page 6 --scan" "reports:--page 7 --scan" "settings:--page 8"
             "sidebar_collapsed:--page 0 --collapse-sidebar")
  foreach(_p IN LISTS _pages)
    string(REGEX REPLACE ":.*" "" _name "${_p}")
    string(REGEX REPLACE "^[^:]*:" "" _args "${_p}")
    add_test(NAME ui_smoke_${_name}
      COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:recoverx_app> -DOUT=${CMAKE_BINARY_DIR}/ui_${_name}.png
              -DIMAGE=${RX_DEMO_IMG} "-DARGS=${_args}" -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_smoke.cmake)
    set_tests_properties(ui_smoke_${_name} PROPERTIES FIXTURES_REQUIRED rx_demo TIMEOUT 150)
  endforeach()

  # Packaging regression test: installs to an isolated prefix and runs the *installed* binaries
  # standalone (clean PATH). Catches exactly the class of bug the ui_smoke_* tests above cannot -
  # see packaging_smoke.cmake's own comment for the list of real issues this caught during M8.
  add_test(NAME packaging_smoke
    COMMAND ${CMAKE_COMMAND} -DBUILD_DIR=${CMAKE_BINARY_DIR} -DPREFIX=${CMAKE_BINARY_DIR}/_packaging_smoke_prefix
            -DIMAGE=${RX_DEMO_IMG} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/packaging_smoke.cmake)
  set_tests_properties(packaging_smoke PROPERTIES FIXTURES_REQUIRED rx_demo TIMEOUT 180)
endif()
