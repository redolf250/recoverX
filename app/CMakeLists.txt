find_package(Qt6 QUIET COMPONENTS Core Gui Qml Quick QuickControls2 Concurrent Test)
if(NOT Qt6_FOUND)
  message(WARNING "Qt 6 not found: skipping the RecoverX desktop application (engine and CLI are unaffected)")
  return()
endif()
qt_standard_project_setup()

set(RX_APP_SOURCES src/main.cpp src/backend.cpp src/backend.h src/models.cpp src/models.h)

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
)
target_link_libraries(recoverx_app PRIVATE recoverx_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Concurrent)
target_include_directories(recoverx_app PRIVATE src)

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
             "results_light:--page 4 --scan --light" "hex:--page 5" "investigations:--page 6 --scan" "reports:--page 7 --scan" "settings:--page 8")
  foreach(_p IN LISTS _pages)
    string(REGEX REPLACE ":.*" "" _name "${_p}")
    string(REGEX REPLACE "^[^:]*:" "" _args "${_p}")
    add_test(NAME ui_smoke_${_name}
      COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:recoverx_app> -DOUT=${CMAKE_BINARY_DIR}/ui_${_name}.png
              -DIMAGE=${RX_DEMO_IMG} "-DARGS=${_args}" -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_smoke.cmake)
    set_tests_properties(ui_smoke_${_name} PROPERTIES FIXTURES_REQUIRED rx_demo TIMEOUT 150)
  endforeach()
endif()
