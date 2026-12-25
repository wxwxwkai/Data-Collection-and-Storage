cmake_minimum_required(VERSION 3.24)

project(PulseLab VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core Gui Widgets Svg Sql PrintSupport Test
)

qt_standard_project_setup(REQUIRES 6.8)

if(MSVC)
    add_compile_options(/utf-8 /permissive- /Zc:__cplusplus /W3 /bigobj)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

set(PULSELAB_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/resources/resources.qrc")

# ---------------------------------------------------------------------------
# Non-UI modules. The UI preview does not open a serial port or generate
# measurements; the storage module owns its local SQLite data file.
# ---------------------------------------------------------------------------
qt_add_library(pulselab_domain STATIC
    src/domain/module_descriptor.h
    src/domain/domain_types.h
    src/domain/domain_types.cpp
    src/domain/acquisition_config.h
    src/domain/acquisition_config.cpp
)
target_include_directories(pulselab_domain PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(pulselab_domain PUBLIC Qt6::Core)

qt_add_library(pulselab_storage STATIC
    src/storage/storage_service.h
    src/storage/storage_service.cpp
    src/storage/storage_error.h
    src/storage/storage_error.cpp
    src/storage/storage_paths.h
    src/storage/storage_paths.cpp
    src/storage/storage_types.h
    src/storage/migrations.h
    src/storage/migrations.cpp
    src/storage/database.h
    src/storage/database.cpp
    src/storage/storage_repository.h
    src/storage/storage_repository.cpp
    src/storage/account_repository.h
    src/storage/account_repository.cpp
    src/storage/backup_service.h
    src/storage/backup_service.cpp
    db/db.qrc
)
target_link_libraries(pulselab_storage PUBLIC pulselab_domain Qt6::Core Qt6::Sql)
target_include_directories(pulselab_storage PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")

qt_add_library(pulselab_datasource STATIC
    src/datasource/data_source.h
    src/datasource/data_source.cpp
    src/datasource/moc_data_source.cpp
    src/datasource/simulated_data_source.h
    src/datasource/simulated_data_source.cpp
    src/datasource/moc_simulated_data_source.cpp
    src/datasource/replay_source.h
    src/datasource/replay_source.cpp
    src/datasource/moc_replay_source.cpp
)
target_link_libraries(pulselab_datasource PUBLIC pulselab_domain Qt6::Core)
# See the pulselab_ui note below: non-ASCII paths preclude AUTOMOC here, so
# the two Q_OBJECT header MOCs are generated explicitly with Qt 6.8.3.
set_target_properties(pulselab_datasource PROPERTIES AUTOMOC OFF)

qt_add_library(pulselab_processing STATIC
    src/processing/signal_processing.h
    src/processing/signal_processing.cpp
    src/processing/signal_processor.h
    src/processing/signal_processor.cpp
)
target_link_libraries(pulselab_processing PUBLIC pulselab_domain Qt6::Core)

qt_add_library(pulselab_services STATIC
    src/services/services_catalog.h
    src/services/services_catalog.cpp
    src/services/password_hasher.h
    src/services/password_hasher.cpp
    src/services/auth_service.h
    src/services/auth_service.cpp
    src/services/subject_device_service.h
    src/services/subject_device_service.cpp
    src/services/acquisition_service.h
    src/services/acquisition_service.cpp
    src/services/monitoring_service.h
    src/services/monitoring_service.cpp
    src/services/monitoring_analytics.h
    src/services/monitoring_analytics.cpp
)
target_link_libraries(pulselab_services PUBLIC
    pulselab_domain pulselab_storage pulselab_datasource pulselab_processing Qt6::Core Qt6::Gui
)

# ---------------------------------------------------------------------------
# Native Qt Widgets preview. No WebEngine, HTML view, or script runtime.
# ---------------------------------------------------------------------------
qt_add_library(pulselab_ui STATIC
    src/ui/theme.h
    src/ui/theme.cpp
    src/ui/main_window.h
    src/ui/main_window.cpp
    src/ui/moc_main_window.cpp
    src/ui/login_window.h
    src/ui/login_window.cpp
    src/ui/moc_login_window.cpp
    src/ui/application_controller.h
    src/ui/application_controller.cpp
    src/ui/moc_application_controller.cpp
    src/ui/account_settings_dialog.h
    src/ui/account_settings_dialog.cpp
    src/ui/moc_account_settings_dialog.cpp
    src/ui/widgets/icon_label.h
    src/ui/widgets/icon_label.cpp
    src/ui/widgets/ui_kit.h
    src/ui/widgets/ui_kit.cpp
    src/ui/widgets/page_header.h
    src/ui/widgets/page_header.cpp
    src/ui/widgets/sidebar.h
    src/ui/widgets/sidebar.cpp
    src/ui/moc_sidebar.cpp
    src/ui/widgets/visual_widgets.h
    src/ui/widgets/visual_widgets.cpp
    src/ui/pages/page.h
    src/ui/pages/page.cpp
    src/ui/moc_page.cpp
    src/ui/pages/subject_device_page.h
    src/ui/pages/subject_device_page.cpp
    src/ui/pages/subject_device_directory.cpp
    src/ui/pages/connection_page.h
    src/ui/pages/connection_page.cpp
    src/ui/pages/workspaces.h
    src/ui/pages/monitoring_alerts_workspaces.cpp
    src/ui/pages/operations_workspaces.cpp
    src/ui/pages/monitoring_page.h
    src/ui/pages/monitoring_page.cpp
    src/ui/pages/alerts_page.h
    src/ui/pages/alerts_page.cpp
    src/ui/pages/history_page.h
    src/ui/pages/history_page.cpp
    src/ui/pages/report_page.h
    src/ui/pages/report_page.cpp
)
target_include_directories(pulselab_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(pulselab_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/ui")
# The source path contains non-ASCII characters. MSBuild's AUTOMOC helper
# cannot spawn moc here, so all meta-object sources for this library are
# generated explicitly with Qt 6.8.3 from the headers and checked in.
set_target_properties(pulselab_ui PROPERTIES AUTOMOC OFF)
target_link_libraries(pulselab_ui PUBLIC
    pulselab_domain pulselab_services Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::PrintSupport Qt6::Sql
)

qt_add_executable(PulseLab WIN32
    src/main.cpp
    "${PULSELAB_RESOURCES}"
)
target_link_libraries(PulseLab PRIVATE pulselab_ui pulselab_services Qt6::Widgets)
set_target_properties(PulseLab PROPERTIES
    WIN32_EXECUTABLE TRUE
    OUTPUT_NAME "PulseLab"
)

# Console administration tool: initialize/query the local store, create a
# consistent online backup, validate it, or restore into an empty data root.
qt_add_executable(pulselab_db
    src/tools/pulselab_db.cpp
)
target_link_libraries(pulselab_db PRIVATE pulselab_storage Qt6::Core Qt6::Sql)
set_target_properties(pulselab_db PROPERTIES OUTPUT_NAME "pulselab_db")

include(CTest)
if(BUILD_TESTING)
    qt_add_executable(tst_ui_smoke
        tests/tst_ui_smoke.cpp
        "${PULSELAB_RESOURCES}"
    )
    # tests/tst_ui_smoke.moc is generated explicitly for the same reason.
    set_target_properties(tst_ui_smoke PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_ui_smoke PRIVATE
        pulselab_ui pulselab_services Qt6::Test Qt6::Widgets
    )
    add_test(NAME pulse_ui_smoke COMMAND tst_ui_smoke)
    set_tests_properties(pulse_ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1"
        TIMEOUT 60
    )

    qt_add_executable(tst_auth
        tests/tst_auth.cpp
        tests/tst_auth.h
        tests/tst_auth_moc.cpp
        "${PULSELAB_RESOURCES}"
    )
    set_target_properties(tst_auth PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_auth PRIVATE
        pulselab_ui pulselab_services pulselab_storage Qt6::Test Qt6::Widgets Qt6::Sql
    )
    target_include_directories(tst_auth PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME pulse_auth COMMAND tst_auth)
    set_tests_properties(pulse_auth PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1"
        TIMEOUT 120
    )

    qt_add_executable(tst_directory
        tests/tst_directory.cpp
        tests/tst_directory.h
        tests/tst_directory_moc.cpp
        "${PULSELAB_RESOURCES}"
    )
    set_target_properties(tst_directory PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_directory PRIVATE
        pulselab_ui pulselab_services pulselab_storage Qt6::Test Qt6::Widgets Qt6::Sql
    )
    target_include_directories(tst_directory PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME pulse_directory COMMAND tst_directory)
    set_tests_properties(pulse_directory PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1"
        TIMEOUT 90
    )

    qt_add_executable(tst_acquisition
        tests/tst_acquisition.cpp
        tests/tst_acquisition.h
        tests/tst_acquisition_moc.cpp
        "${PULSELAB_RESOURCES}"
    )
    set_target_properties(tst_acquisition PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_acquisition PRIVATE
        pulselab_ui pulselab_services pulselab_storage Qt6::Test Qt6::Widgets Qt6::Sql
    )
    target_include_directories(tst_acquisition PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME pulse_acquisition COMMAND tst_acquisition)
    set_tests_properties(pulse_acquisition PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1"
        TIMEOUT 120
    )

    qt_add_executable(tst_processing
        tests/tst_processing.cpp
        tests/tst_processing.h
        tests/tst_processing_moc.cpp
    )
    set_target_properties(tst_processing PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_processing PRIVATE
        pulselab_processing pulselab_datasource Qt6::Test Qt6::Core
    )
    target_include_directories(tst_processing PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME pulse_processing COMMAND tst_processing)
    set_tests_properties(pulse_processing PROPERTIES
        TIMEOUT 120
    )

    qt_add_executable(tst_storage
        tests/tst_storage.h
        tests/tst_storage.cpp
        tests/tst_storage_moc.cpp
    )
    # Keep the test independent of AUTOMOC in source trees whose path contains
    # non-ASCII characters. tests/tst_storage_moc.cpp is generated by moc 6.8.3.
    set_target_properties(tst_storage PROPERTIES AUTOMOC OFF)
    target_link_libraries(tst_storage PRIVATE
        pulselab_storage Qt6::Test Qt6::Core Qt6::Sql
    )
    target_include_directories(tst_storage PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    add_test(NAME pulse_storage COMMAND tst_storage)
    set_tests_properties(pulse_storage PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 120
    )

    # Developer utility: renders the real QWidget pages into PNG files for
    # design review. It is not linked into, or needed by, PulseLab.
    qt_add_executable(pulse_preview_capture
        tests/preview_capture.cpp
        "${PULSELAB_RESOURCES}"
    )
    target_link_libraries(pulse_preview_capture PRIVATE
        pulselab_ui pulselab_services Qt6::Widgets Qt6::Gui
    )

    # Developer utility: emits deterministic algorithm-reference results for
    # the synthetic source scenarios. It does not open a device or UI.
    qt_add_executable(pulselab_signal_reference
        tools/signal_reference.cpp
    )
    target_link_libraries(pulselab_signal_reference PRIVATE
        pulselab_processing pulselab_datasource Qt6::Core
    )
endif()
