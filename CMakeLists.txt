cmake_minimum_required(VERSION 3.21)
project(InkDesk VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(MSVC)
    add_compile_options(/utf-8 /EHsc /W3 /permissive- /Zc:__cplusplus)
    add_compile_definitions(NOMINMAX UNICODE _UNICODE WIN32_LEAN_AND_MEAN)

    # Localized cl.exe can emit UTF-8 even when CMake detected the console
    # code page. A mismatched /showIncludes prefix leaves Ninja with zero
    # header dependencies, mixing incompatible object files after edits.
    if(CMAKE_GENERATOR MATCHES "Ninja" AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        set(probe "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/inkdesk-includes.cpp")
        file(WRITE "${probe}" "#include <stddef.h>\n")
        execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /nologo /Zs /showIncludes "${probe}"
                        OUTPUT_VARIABLE includes ENCODING UTF-8 RESULT_VARIABLE status)
        if(status EQUAL 0 AND includes MATCHES "([^\r\n]+: +)[A-Za-z]:[/\\\\]")
            set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_MATCH_1}")
        endif()
    endif()
endif()

find_package(Qt6 6.6 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Sql
    Concurrent
    Test
)

# ------------------------------------------------------------------------------
# Core Library (no dependency on UI or theme)
# ------------------------------------------------------------------------------
add_library(inkdesk_core STATIC
    src/core/AppConfig.h
    src/core/AppConfig.cpp
    src/core/library/BookModels.h
    src/core/library/LibraryStats.h
    src/core/library/LibraryStats.cpp
    src/core/library/LibraryWatch.h
    src/core/library/LibraryWatch.cpp
    src/core/library/MetadataCleaner.h
    src/core/library/MetadataCleaner.cpp
    src/core/library/KindleClippingsParser.h
    src/core/library/KindleClippingsParser.cpp
    src/core/library/CalibreRepository.h
    src/core/library/CalibreRepository.cpp
    src/core/library/CalibreWriteQueue.h
    src/core/library/CalibreWriteQueue.cpp
    src/core/library/MangaSourceScanner.h
    src/core/library/MangaSourceScanner.cpp
    src/core/library/ImportIndex.h
    src/core/library/ImportIndex.cpp
    src/core/converter/ZipArchive.h
    src/core/converter/ZipArchive.cpp
    src/core/converter/MobiSplitter.h
    src/core/converter/MobiSplitter.cpp
    src/core/converter/ExthPatcher.h
    src/core/converter/ExthPatcher.cpp
    src/core/converter/MangaPipeline.h
    src/core/converter/MangaPipeline.cpp
    src/core/converter/BookPipeline.h
    src/core/converter/BookPipeline.cpp
    src/core/converter/PdfOptimizer.h
    src/core/converter/PdfOptimizer.cpp
    src/core/device/IKindleTransport.h
    src/core/device/WpdTransport.h
    src/core/device/WpdTransport.cpp
    src/core/device/ShellMtpTransport.h
    src/core/device/ShellMtpTransport.cpp
    src/core/jobs/JobQueueManager.h
    src/core/jobs/JobQueueManager.cpp
)

target_include_directories(inkdesk_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(inkdesk_core PUBLIC
    Qt6::Core
    Qt6::CorePrivate
    Qt6::Gui
    Qt6::Sql
    Qt6::Concurrent
    ole32
    oleaut32
    portabledeviceguids
    shell32
    psapi
)

# ------------------------------------------------------------------------------
# Theme & Dynamic Micro-Glow UI Kit
# ------------------------------------------------------------------------------
add_library(inkdesk_theme STATIC
    src/theme/ThemePalette.h
    src/theme/ThemeManager.h
    src/theme/ThemeManager.cpp
    src/theme/PaperCanvas.h
    src/theme/PaperCanvas.cpp
    src/theme/GlowWidgets.h
    src/theme/GlowWidgets.cpp
    src/theme/WindowBackdrop.h
    src/theme/WindowBackdrop.cpp
)

target_include_directories(inkdesk_theme PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(inkdesk_theme PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    dwmapi
)

# ------------------------------------------------------------------------------
# Main Desktop Executable
# ------------------------------------------------------------------------------
add_executable(InkDesk WIN32
    src/main.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/BookDetailDrawer.h
    src/ui/BookDetailDrawer.cpp
    src/ui/DashboardView.h
    src/ui/DashboardView.cpp
    src/ui/CalibreLibraryView.h
    src/ui/CalibreLibraryView.cpp
    src/ui/MangaSourcesView.h
    src/ui/MangaSourcesView.cpp
    src/ui/QueueView.h
    src/ui/QueueView.cpp
    src/ui/DeviceToolboxView.h
    src/ui/DeviceToolboxView.cpp
    src/ui/ClippingsView.h
    src/ui/ClippingsView.cpp
    src/ui/StatisticsView.h
    src/ui/StatisticsView.cpp
    resources/inkdesk.rc
)

target_link_libraries(InkDesk PRIVATE
    inkdesk_core
    inkdesk_theme
    Qt6::Widgets
)

# ------------------------------------------------------------------------------
# Unit Tests
# ------------------------------------------------------------------------------
enable_testing()

function(add_inkdesk_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE inkdesk_core inkdesk_theme Qt6::Test Qt6::Widgets)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_inkdesk_test(test_metadata_cleaner tests/test_metadata_cleaner.cpp)
add_inkdesk_test(test_zip_and_exth tests/test_zip_and_exth.cpp)
add_inkdesk_test(test_pipelines tests/test_pipelines.cpp)
add_inkdesk_test(test_calibre_repo tests/test_calibre_repo.cpp)
add_inkdesk_test(test_job_queue tests/test_job_queue.cpp)
add_inkdesk_test(test_clippings_parser tests/test_clippings_parser.cpp)
add_inkdesk_test(test_library_stats tests/test_library_stats.cpp)
add_inkdesk_test(test_statistics_live tests/test_statistics_live.cpp)
target_sources(test_statistics_live PRIVATE src/ui/StatisticsView.cpp src/ui/StatisticsView.h)

# Stage 0 theme-cache / lazy-library performance suite. Needs the real
# CalibreLibraryView (Q_OBJECT + delegate + async cover pool), so it cannot
# go through the single-source add_inkdesk_test() helper.
add_executable(test_theme_and_library_perf
    tests/test_theme_and_library_perf.cpp
    src/ui/CalibreLibraryView.h
    src/ui/CalibreLibraryView.cpp
    src/ui/MangaSourcesView.h
    src/ui/MangaSourcesView.cpp
)
target_link_libraries(test_theme_and_library_perf PRIVATE
    inkdesk_core
    inkdesk_theme
    Qt6::Test
    Qt6::Widgets
)
add_test(NAME test_theme_and_library_perf COMMAND test_theme_and_library_perf)

if(WIN32)
    # Keep QtTest scratch files in the build tree. Some Windows installations
    # deny workspace binaries write access to the user's global TEMP folder.
    set(test_temp "${CMAKE_CURRENT_BINARY_DIR}/test-tmp")
    file(MAKE_DIRECTORY "${test_temp}")
    get_property(inkdesk_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${inkdesk_tests} PROPERTIES
        ENVIRONMENT "TEMP=${test_temp};TMP=${test_temp};QT_QPA_PLATFORM=offscreen")
endif()

# ------------------------------------------------------------------------------
# Standalone Zero-Dependency Windows Installer / Uninstaller
# ------------------------------------------------------------------------------
option(INKDESK_BUILD_INSTALLER "Build InkDesk-Setup.exe with embedded payload" OFF)
set(INKDESK_PAYLOAD_ZIP "" CACHE FILEPATH "Path to InkDesk payload zip to embed in setup")

if(INKDESK_BUILD_INSTALLER)
    add_executable(InkDesk-Setup WIN32
        installer/setup_main.cpp
        installer/setup.rc
    )
    if(INKDESK_PAYLOAD_ZIP AND EXISTS "${INKDESK_PAYLOAD_ZIP}")
        target_compile_definitions(InkDesk-Setup PRIVATE INKDESK_HAS_PAYLOAD=1)
        set_source_files_properties(installer/setup.rc PROPERTIES
            COMPILE_DEFINITIONS "INKDESK_HAS_PAYLOAD=1;INKDESK_PAYLOAD_FILE=\"${INKDESK_PAYLOAD_ZIP}\""
        )
    endif()
    target_link_libraries(InkDesk-Setup PRIVATE
        comctl32
        dwmapi
        gdi32
        ole32
        shell32
        shlwapi
        user32
        advapi32
        uuid
    )
endif()
