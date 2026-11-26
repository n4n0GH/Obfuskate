# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(obfuskate VERSION 0.3.0 LANGUAGES CXX)

set(APP_ID "io.github.n4n0gh.obfuskate")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(QT_MIN_VERSION "6.6")
set(KF_MIN_VERSION "6.8")

find_package(ECM ${KF_MIN_VERSION} REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs)
include(KDECMakeSettings)
include(FeatureSummary)

find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Widgets)
find_package(KF6 ${KF_MIN_VERSION} REQUIRED COMPONENTS Kirigami I18n CoreAddons)
# Reads the metadata of pictures and writes what is kept of it
find_package(LibExiv2 0.28 REQUIRED)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0004 NEW)

add_subdirectory(src)

# Launcher entry, Dolphin context menu entry, metadata, and icon
configure_file(data/${APP_ID}.desktop.in ${APP_ID}.desktop @ONLY)
configure_file(data/obfuskate-servicemenu.desktop.in obfuskate-servicemenu.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${APP_ID}.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# Dolphin only trusts service menus in the home directory when they are executable
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/obfuskate-servicemenu.desktop
        DESTINATION ${KDE_INSTALL_DATADIR}/kio/servicemenus RENAME obfuskate.desktop)
install(FILES data/${APP_ID}.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES data/${APP_ID}.svg DESTINATION ${KDE_INSTALL_ICONDIR}/hicolor/scalable/apps)

feature_summary(WHAT ALL INCLUDE_QUIET_PACKAGES FATAL_ON_MISSING_REQUIRED_PACKAGES)
