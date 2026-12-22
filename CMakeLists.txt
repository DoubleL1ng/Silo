cmake_minimum_required(VERSION 3.20)
project(Silo VERSION 2.3.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Widgets Gui Svg Network Concurrent)
add_executable(Silo
    main.cpp CoreChecks.cpp UiChecks.cpp FixChecks.cpp AppSettings.h
    HistoryEntry.h HistoryEntry.cpp ClipboardService.h ClipboardService.cpp
    HistoryRepository.h HistoryRepository.cpp HistoryModel.h HistoryModel.cpp
    HistoryItemDelegate.h HistoryItemDelegate.cpp
    MainWindow.h MainWindow.cpp SidebarEmptyState.h ExitDialog.h ExitDialog.cpp SettingsDialog.h SettingsDialog.cpp ThemeManager.h
    PopupMenuStyle.h PopupMenuStyle.cpp
    LauncherEntry.h LauncherStore.h LauncherStore.cpp LauncherModel.h LauncherModel.cpp
    LauncherShell.h LauncherShell.cpp LauncherPage.h LauncherPage.cpp
    LauncherGrid.h LauncherGrid.cpp LauncherDialogs.h LauncherDialogs.cpp
    CaptureTool.h CaptureTool.cpp CaptureGeometry.h ImageViewer.h ImageViewer.cpp
    HistoryDetail.h HistoryDetail.cpp WindowPlacement.h FileSaver.h FileSaver.cpp
    TrayIcon.h TrayIcon.cpp resources.qrc)
target_compile_definitions(Silo PRIVATE SILO_VERSION="${PROJECT_VERSION}")
target_link_libraries(Silo PRIVATE Qt6::Widgets Qt6::Gui Qt6::Svg Qt6::Network Qt6::Concurrent)
if(WIN32)
    enable_language(RC)
    configure_file(app_version.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app_version.rc @ONLY)
    target_sources(Silo PRIVATE app_icon.rc ${CMAKE_CURRENT_BINARY_DIR}/app_version.rc)
    target_link_libraries(Silo PRIVATE dwmapi user32 shell32 ole32 gdi32 uuid)
    set_target_properties(Silo PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if(MSVC)
    target_compile_options(Silo PRIVATE /utf-8 /W4)
endif()
