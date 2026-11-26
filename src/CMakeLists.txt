# SPDX-License-Identifier: GPL-3.0-or-later
qt_add_executable(obfuskate
    main.cpp
    document.cpp document.h
    metadata.cpp metadata.h
    pageview.cpp pageview.h
)

qt_add_qml_module(obfuskate
    URI io.github.n4n0gh.obfuskate
    VERSION 1.0
    QML_FILES qml/Main.qml
    NO_IMPORT_SCAN
)

target_compile_definitions(obfuskate PRIVATE
    APP_ID="${APP_ID}"
    APP_VERSION="${PROJECT_VERSION}"
    TRANSLATION_DOMAIN="obfuskate"
)

target_link_libraries(obfuskate PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Widgets
    KF6::I18n KF6::I18nQml KF6::CoreAddons
    LibExiv2::LibExiv2
)

install(TARGETS obfuskate ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})
