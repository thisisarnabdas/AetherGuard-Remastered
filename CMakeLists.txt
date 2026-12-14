cmake_minimum_required(VERSION 3.21)

project(AetherGuard
    VERSION 1.0.0
    DESCRIPTION "A private, local-first password manager — modern C++ / Qt 6 / QML"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(AETHERGUARD_SMOKE "Compile the offscreen screenshot QA driver into the app" OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# Qt 6.12 (Wayland-capable build: qtwayland modules must be present on Linux)
# ---------------------------------------------------------------------------
# Built against Qt 6.12; 6.8+ is sufficient for every API used, which keeps
# the Linux (Arch) build working on slightly older distro Qt releases.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network Xml Concurrent Test)

# ---------------------------------------------------------------------------
# Botan 3 (pure C++ crypto: Argon2id, AES-256-GCM, CSPRNG, HMAC)
# MSYS2:  pacman -S mingw-w64-ucrt-x86_64-botan
# Debian: apt install libbotan-3-dev        Fedora: botan3-devel
# vcpkg:  vcpkg install botan
# ---------------------------------------------------------------------------
find_package(Botan 3 QUIET)
if(NOT Botan_FOUND)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(BOTAN botan-3)
    endif()
    if(NOT BOTAN_FOUND)
        message(FATAL_ERROR "Botan 3 not found. Install libbotan-3-dev / mingw-w64-ucrt-x86_64-botan, or use vcpkg.")
    endif()
endif()

# ---------------------------------------------------------------------------
# Core library (everything except main()) — also linked by the tests.
# ---------------------------------------------------------------------------
add_library(aetherguard_core STATIC
    src/Crypto.cpp
    src/PasswordGenerator.cpp
    src/Totp.cpp
    src/Vault.cpp
    src/EntryModel.cpp
    src/VaultManager.cpp
    src/SyncthingManager.cpp
)
add_library(AetherGuard::core ALIAS aetherguard_core)

target_include_directories(aetherguard_core PUBLIC src)
target_link_libraries(aetherguard_core
    PUBLIC
        Qt6::Core Qt6::Gui Qt6::Qml Qt6::Network Qt6::Xml Qt6::Concurrent)
if(DEFINED Botan_FOUND AND Botan_FOUND)
    # Config-file build provides Botan::Botan
    if(TARGET Botan::Botan)
        target_link_libraries(aetherguard_core PUBLIC Botan::Botan)
    else()
        target_link_libraries(aetherguard_core PUBLIC Botan)
    endif()
else()
    target_include_directories(aetherguard_core PUBLIC ${BOTAN_INCLUDE_DIRS})
    target_link_libraries(aetherguard_core PUBLIC ${BOTAN_LIBRARIES})
    target_link_directories(aetherguard_core PUBLIC ${BOTAN_LIBRARY_DIRS})
endif()

if(UNIX AND NOT APPLE)
    target_link_libraries(aetherguard_core PRIVATE pthread)
endif()

# Security hardening flags (best effort, compiler dependent)
if(MSVC)
    target_compile_options(aetherguard_core PRIVATE /sdl /guard:cf)
else()
    target_compile_options(aetherguard_core PRIVATE
        -Wall -Wextra -Wpedantic -fstack-protector-strong
        $<$<CONFIG:Release>:-fvisibility=hidden>)
endif()

# ---------------------------------------------------------------------------
# Application
# ---------------------------------------------------------------------------
qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(aetherguard src/main.cpp)
add_executable(AetherGuard::aetherguard ALIAS aetherguard)
set_target_properties(aetherguard PROPERTIES
    OUTPUT_NAME "AetherGuard"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE)
if(AETHERGUARD_SMOKE)
    # Console subsystem so QA runs surface stderr in terminals/CI logs.
    set_property(TARGET aetherguard PROPERTY WIN32_EXECUTABLE FALSE)
    target_compile_definitions(aetherguard PRIVATE AETHERGUARD_SMOKE=1)
endif()

target_link_libraries(aetherguard PRIVATE aetherguard_core Qt6::Quick)

# Optional system-tray icon (quick lock). Wayland-native setups may not show
# it (no StatusNotifier host); the app is fully functional without it.
find_package(Qt6 COMPONENTS Widgets QUIET)
if(Qt6Widgets_FOUND)
    target_link_libraries(aetherguard PRIVATE Qt6::Widgets)
    target_compile_definitions(aetherguard PRIVATE AETHERGUARD_HAS_TRAY=1)
endif()

set_source_files_properties(qml/components/Theme.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(aetherguard
    URI AetherGuard
    VERSION 1.0
    # Avoid build/AetherGuard/ (module output) colliding with the
    # extensionless Linux executable named "AetherGuard" at build root.
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml_modules
    QML_FILES
        qml/Main.qml
        qml/LockScreen.qml
        qml/VaultView.qml
        qml/EntryDetail.qml
        qml/EntryEditor.qml
        qml/GeneratorPopup.qml
        qml/SettingsDialog.qml
        qml/SyncPanel.qml
        qml/components/Theme.qml
        qml/components/AppButton.qml
        qml/components/AppTextField.qml
        qml/components/PasswordField.qml
        qml/components/StrengthBar.qml
        qml/components/Toast.qml
        qml/components/ConfirmDialog.qml
        qml/components/ToggleSwitch.qml
        qml/components/ShieldLogo.qml
    RESOURCES
        assets/aetherguard.svg
        assets/LICENSE.txt
)

# ---------------------------------------------------------------------------
# Bundled Syncthing (optional at build time; fetched by packaging scripts)
# Drop a `syncthing` / `syncthing.exe` next to the executable (or into
# ${CMAKE_BINARY_DIR}/bundled-syncthing/) and it is deployed automatically.
# ---------------------------------------------------------------------------
set(SYNCTHING_BINARY "" CACHE FILEPATH "Path to a syncthing binary to bundle")
if(NOT SYNCTHING_BINARY)
    foreach(_st_dir IN ITEMS
            "${CMAKE_BINARY_DIR}/bundled-syncthing"
            "${CMAKE_CURRENT_SOURCE_DIR}/bundled-syncthing")
        if(EXISTS "${_st_dir}/syncthing.exe")
            set(SYNCTHING_BINARY "${_st_dir}/syncthing.exe")
        elseif(EXISTS "${_st_dir}/syncthing")
            set(SYNCTHING_BINARY "${_st_dir}/syncthing")
        endif()
    endforeach()
endif()
if(SYNCTHING_BINARY AND EXISTS "${SYNCTHING_BINARY}")
    message(STATUS "Bundling Syncthing: ${SYNCTHING_BINARY}")
    add_custom_command(TARGET aetherguard POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${SYNCTHING_BINARY}"
                "$<TARGET_FILE_DIR:aetherguard>/$<IF:$<PLATFORM_ID:Windows>,syncthing.exe,syncthing>"
        COMMENT "Copying bundled syncthing next to AetherGuard")
    install(FILES "${SYNCTHING_BINARY}"
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            RENAME $<IF:$<PLATFORM_ID:Windows>,syncthing.exe,syncthing>)
endif()

# ---------------------------------------------------------------------------
# Install / deploy
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS aetherguard BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(WIN32)
    target_sources(aetherguard PRIVATE packaging/aetherguard.rc)
    # Deploy Qt runtime next to the exe (portable layout; CPack NSIS below
    # wraps the same tree into AetherGuard-<version>-windows-installer.exe)
    find_program(WINDEPLOYQT_EXE windeployqt HINTS "${Qt6_DIR}/../../../bin")
    if(WINDEPLOYQT_EXE AND NOT AETHERGUARD_SMOKE)
        add_custom_command(TARGET aetherguard POST_BUILD
            COMMAND "${WINDEPLOYQT_EXE}" --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml"
                    --no-translations --no-opengl-sw
                    "$<TARGET_FILE:aetherguard>"
            COMMENT "Running windeployqt")
    endif()
    if(TARGET Botan::Botan)
        add_custom_command(TARGET aetherguard POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:Botan::Botan>"
                    "$<TARGET_FILE_DIR:aetherguard>"
            COMMENT "Copying Botan runtime")
    endif()
    # MinGW GCC runtime (windeployqt does not deploy these). Without them
    # the exe fails to load on machines without the MSYS2 toolchain.
    # Recursive third-party runtime deps (zstd/icu/freetype/...) via objdump.
    file(TO_CMAKE_PATH "${Qt6_DIR}/../../../bin" _qt_bindir)
    get_filename_component(_qt_bindir "${_qt_bindir}" ABSOLUTE)
    find_program(_objdump NAMES objdump HINTS "${_qt_bindir}")
    if(_objdump)
        add_custom_command(TARGET aetherguard POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                    -DEXE=$<TARGET_FILE:aetherguard>
                    -DDEST_DIR=$<TARGET_FILE_DIR:aetherguard>
                    -DSEARCH_DIR=${_qt_bindir}
                    -DOBJDUMP=${_objdump}
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DeployRuntimeDeps.cmake"
            COMMENT "Deploying runtime DLL dependencies (objdump)")
    else()
        message(WARNING "objdump not found — third-party runtime DLLs will not be deployed")
    endif()
    foreach(_gccrt IN ITEMS libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll)
        unset(_gccrt_path CACHE)
        find_file(_gccrt_path ${_gccrt}
                  HINTS "${Qt6_DIR}/../../../bin")
        if(_gccrt_path)
            add_custom_command(TARGET aetherguard POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_gccrt_path}"
                        "$<TARGET_FILE_DIR:aetherguard>"
                COMMENT "Copying GCC runtime ${_gccrt}")
        else()
            message(WARNING "GCC runtime not found (not deployed): ${_gccrt}")
        endif()
    endforeach()
    set(CPACK_GENERATOR "NSIS;ZIP")
    set(CPACK_PACKAGE_NAME "AetherGuard")
    set(CPACK_PACKAGE_VENDOR "AetherGuard contributors")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Private, local-first password manager (Qt 6 / QML)")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/assets/LICENSE.txt")
    set(CPACK_PACKAGE_FILE_NAME "AetherGuard-${PROJECT_VERSION}-windows-x64")
    set(CPACK_NSIS_DISPLAY_NAME "AetherGuard")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_CREATE_ICONS_EXTRA
        "CreateShortCut '$INSTDIR\\\\AetherGuard.exe' '' '' '$INSTDIR\\\\AetherGuard.exe' 0")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA
        "Delete '$SMPROGRAMS\\\\AetherGuard.lnk'")

    # Stage the windeployqt-produced runtime (DLLs + QML/plugin tree sitting
    # next to the exe in the build dir) into the install prefix so both the
    # NSIS installer and the portable ZIP are self-contained.
    set(_ag_stage_code [[
        set(_bindir "__AG_BINDIR__")
        set(_dest "__AG_PREFIX__")
        file(GLOB _dlls "${_bindir}/*.dll")
        foreach(_f IN LISTS _dlls)
            file(INSTALL "${_f}" DESTINATION "${_dest}")
        endforeach()
        foreach(_d IN ITEMS platforms styles imageformats iconengines tls generic networkinformation qml qmltooling)
            if(EXISTS "${_bindir}/${_d}")
                file(INSTALL "${_bindir}/${_d}" DESTINATION "${_dest}")
            endif()
        endforeach()
        # Portable qt.conf (the build-tree one contains absolute paths).
        file(WRITE "${_dest}/qt.conf" "[Paths]\nPrefix = .\nPlugins = .\nQmlImports = qml\n")
    ]])
    string(REPLACE "__AG_BINDIR__" "${CMAKE_BINARY_DIR}" _ag_stage_code "${_ag_stage_code}")
    string(REPLACE "__AG_PREFIX__" "\${CMAKE_INSTALL_PREFIX}/bin" _ag_stage_code "${_ag_stage_code}")
    install(CODE "${_ag_stage_code}")
endif()

if(UNIX AND NOT APPLE)
    install(FILES packaging/aetherguard.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/aetherguard.svg
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
            RENAME aetherguard.svg)
endif()

include(CPack)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING)
    add_executable(aetherguard_tests tests/tst_aetherguard.cpp)
    target_link_libraries(aetherguard_tests PRIVATE aetherguard_core Qt6::Test)
    add_test(NAME aetherguard_tests COMMAND aetherguard_tests)
    # MSYS2 layouts keep plugins under share/qt6/plugins; lib/qt6 also works
    # for official Qt installs. The path-list separator is ';' on Windows
    # and ':' elsewhere — getting this wrong makes QT_PLUGIN_PATH one bogus
    # entry, the offscreen plugin is not found, and the test hangs forever
    # on Qt's modal "no platform plugin" dialog.
    if(WIN32)
        set(_ag_plugin_path "${Qt6_DIR}/../../../share/qt6/plugins")
    else()
        set(_ag_plugin_path "${Qt6_DIR}/../../../share/qt6/plugins:${Qt6_DIR}/../../../lib/qt6/plugins")
    endif()
    set_tests_properties(aetherguard_tests PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${_ag_plugin_path}")
endif()
