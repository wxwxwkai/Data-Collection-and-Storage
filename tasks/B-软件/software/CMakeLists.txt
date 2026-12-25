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
# Non-UI modules. These are deliberately metadata-only skeletons: step 02
# does not open a database, touch a serial port, or generate measurements.
# ---------------------------------------------------------------------------
qt_add_library(pulselab_domain STATIC
    src/domain/module_descriptor.h
    src/domain/domain_types.h
    src/domain/domain_types.cpp
)
target_include_directories(pulselab_domain PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(pulselab_domain PUBLIC Qt6::Core)

qt_add_library(pulselab_storage STATIC
    src/storage/storage_service.h
    src/storage/storage_service.cpp
)
target_link_libraries(pulselab_storage PUBLIC pulselab_domain Qt6::Core Qt6::Sql)

qt_add_library(pulselab_datasource STATIC
    src/datasource/data_source.h
    src/datasource/data_source.cpp
)
target_link_libraries(pulselab_datasource PUBLIC pulselab_domain Qt6::Core)

qt_add_library(pulselab_processing STATIC
    src/processing/signal_processing.h
    src/processing/signal_processing.cpp
)
target_link_libraries(pulselab_processing PUBLIC pulselab_domain Qt6::Core)

qt_add_library(pulselab_services STATIC
    src/services/services_catalog.h
    src/services/services_catalog.cpp
)
target_link_libraries(pulselab_services PUBLIC
    pulselab_domain pulselab_storage pulselab_datasource pulselab_processing Qt6::Core
)

# ---------------------------------------------------------------------------
# Native Qt Widgets preview. No WebEngine, HTML view, or script runtime.
# ---------------------------------------------------------------------------
qt_add_library(pulselab_ui STATIC
    src/ui/theme.h
    src/ui/theme.cpp
    src/ui/main_window.h
    src/ui/main_window.cpp
    src/ui/widgets/icon_label.h
    src/ui/widgets/icon_label.cpp
    src/ui/widgets/ui_kit.h
    src/ui/widgets/ui_kit.cpp
    src/ui/widgets/page_header.h
    src/ui/widgets/page_header.cpp
    src/ui/widgets/sidebar.h
    src/ui/widgets/sidebar.cpp
    src/ui/widgets/visual_widgets.h
    src/ui/widgets/visual_widgets.cpp
    src/ui/pages/page.h
    src/ui/pages/page.cpp
    src/ui/pages/subject_device_page.h
    src/ui/pages/subject_device_page.cpp
    src/ui/pages/connection_page.h
    src/ui/pages/connection_page.cpp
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
target_link_libraries(pulselab_ui PUBLIC
    pulselab_domain Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Svg Qt6::PrintSupport Qt6::Sql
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

include(CTest)
if(BUILD_TESTING)
    qt_add_executable(tst_ui_smoke
        tests/tst_ui_smoke.cpp
        "${PULSELAB_RESOURCES}"
    )
    target_link_libraries(tst_ui_smoke PRIVATE
        pulselab_ui pulselab_services Qt6::Test Qt6::Widgets
    )
    add_test(NAME pulse_ui_smoke COMMAND tst_ui_smoke)
    set_tests_properties(pulse_ui_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1"
        TIMEOUT 60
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
endif()
