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
# The smoke driver grabs desktop windows; never compile it into an APK.
if(ANDROID)
    set(AETHERGUARD_SMOKE OFF CACHE BOOL "" FORCE)
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# Qt 6.12 (Wayland-capable build: qtwayland modules must be present on Linux)
# ---------------------------------------------------------------------------
# Built against Qt 6.12; 6.8+ is sufficient for every API used, which keeps
# the Linux (Arch) build working on slightly older distro Qt releases.
# Android kits have no Qt Test module in the app build (tests stay desktop).
# (No QtXml: nothing in src/, qml/ or tests/ uses it — don't link what
# the app doesn't need, on either platform.)
if(ANDROID)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network Concurrent)
else()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick Network Concurrent Test)
endif()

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
        message(FATAL_ERROR "Botan 3 not found. Install libbotan-3-dev / mingw-w64-ucrt-x86_64-botan, or use vcpkg (Android: vcpkg install botan:arm64-android --triplet arm64-android, then pass -DBotan_DIR=<vcpkg_installed>/arm64-android/share/botan). See docs/android.md.")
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
    src/VaultSyncEngine.cpp
    src/PlatformFiles.cpp
)
add_library(AetherGuard::core ALIAS aetherguard_core)

target_include_directories(aetherguard_core PUBLIC src)
target_link_libraries(aetherguard_core
    PUBLIC
        Qt6::Core Qt6::Gui Qt6::Qml Qt6::Network Qt6::Concurrent)
if(DEFINED Botan_FOUND AND Botan_FOUND)
    # Config-file builds provide Botan::Botan (shared/MSYS2) or
    # Botan::Botan-static (vcpkg static triplets, e.g. arm64-android).
    # Pick whichever target the config actually defined — linking a
    # bare "Botan" name instead would silently drop the include dirs.
    if(TARGET Botan::Botan)
        target_link_libraries(aetherguard_core PUBLIC Botan::Botan)
    elseif(TARGET Botan::Botan-static)
        target_link_libraries(aetherguard_core PUBLIC Botan::Botan-static)
    elseif(TARGET botan::botan-static)
        target_link_libraries(aetherguard_core PUBLIC botan::botan-static)
    elseif(TARGET Botan::Botan-shared)
        target_link_libraries(aetherguard_core PUBLIC Botan::Botan-shared)
    elseif(TARGET botan::botan)
        target_link_libraries(aetherguard_core PUBLIC botan::botan)
    else()
        target_link_libraries(aetherguard_core PUBLIC Botan)
    endif()
else()
    target_include_directories(aetherguard_core PUBLIC ${BOTAN_INCLUDE_DIRS})
    target_link_libraries(aetherguard_core PUBLIC ${BOTAN_LIBRARIES})
    target_link_directories(aetherguard_core PUBLIC ${BOTAN_LIBRARY_DIRS})
endif()

# pthreads live in libc on Android (bionic); no separate link needed.
if(UNIX AND NOT APPLE AND NOT ANDROID)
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
# On Android, qt_add_executable() creates a shared library loaded by the
# Java activity, not an executable — and add_executable(ALIAS) only
# accepts real executables, so it fails every Android configure.
# Nothing in the tree uses the alias on Android; guard it.
if(NOT ANDROID)
    add_executable(AetherGuard::aetherguard ALIAS aetherguard)
endif()
set_target_properties(aetherguard PROPERTIES
    OUTPUT_NAME "AetherGuard"
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE)

if(ANDROID)
    # APK packaging (arm64-v8a — the only Android ABI we ship); the
    # NDK toolchain file selects it via ANDROID_ABI.
    # The manifest declares only normal (no-prompt) permissions —
    # INTERNET + Wi-Fi state for sync discovery — and no legacy storage
    # permissions: file access goes through the SAF picker.
    set_target_properties(aetherguard PROPERTIES
        QT_ANDROID_PACKAGE_NAME "org.aetherguard.app"
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        QT_ANDROID_APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/aetherguard-512.png"
        QT_ANDROID_VERSION_CODE 1
        QT_ANDROID_VERSION_NAME "${PROJECT_VERSION}"
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 35)
    # Release signing (optional): set QT_ANDROID_KEYSTORE_PATH /
    # _ALIAS / _PASSCODE in the environment and androiddeployqt will
    # sign with that keystore instead of generating a debug one.
    # (CI signs externally with apksigner and leaves this unset.)
    if(DEFINED ENV{QT_ANDROID_KEYSTORE_PATH})
        set_target_properties(aetherguard PROPERTIES
            QT_ANDROID_SIGN_APK TRUE
            QT_ANDROID_KEYSTORE_PATH "$ENV{QT_ANDROID_KEYSTORE_PATH}"
            QT_ANDROID_KEYSTORE_ALIAS "$ENV{QT_ANDROID_KEYSTORE_ALIAS}"
            QT_ANDROID_KEYSTORE_PASSCODE "$ENV{QT_ANDROID_KEYSTORE_PASSCODE}")
    endif()
    # OpenSSL for QSslSocket: the Qt Android package does not bundle
    # libssl/libcrypto, and the sync engine is TLS-only — without these
    # the APK has no working TLS backend on most devices (Qt docs:
    # "Adding OpenSSL Support for Android", KDAB android_openssl).
    include(FetchContent)
    # Pinned to a commit (not master.tarball): the APK bundles these
    # prebuilt OpenSSL libraries, so their version must be reproducible.
    FetchContent_Declare(android_openssl
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        URL https://github.com/KDAB/android_openssl/archive/b71f1470962019bd89534a2919f5925f93bc5779.zip)
    FetchContent_MakeAvailable(android_openssl)
    include("${android_openssl_SOURCE_DIR}/android_openssl.cmake")
    add_android_openssl_libraries(aetherguard)
    # If Botan was built shared for Android, bundle its .so in the APK.
    # (The documented vcpkg triplets build it static, so this is a no-op
    # for the standard setup.)
    if(TARGET Botan::Botan)
        get_target_property(_botan_lib_type Botan::Botan TYPE)
        if(_botan_lib_type STREQUAL "SHARED_LIBRARY")
            set_target_properties(aetherguard PROPERTIES
                QT_ANDROID_EXTRA_LIBS "$<TARGET_FILE:Botan::Botan>")
        endif()
    endif()
endif()
if(AETHERGUARD_SMOKE)
    # Console subsystem so QA runs surface stderr in terminals/CI logs.
    set_property(TARGET aetherguard PROPERTY WIN32_EXECUTABLE FALSE)
    target_compile_definitions(aetherguard PRIVATE AETHERGUARD_SMOKE=1)
endif()

target_link_libraries(aetherguard PRIVATE aetherguard_core Qt6::Quick)

# Optional system-tray icon (quick lock). Wayland-native setups may not show
# it (no StatusNotifier host); the app is fully functional without it.
# Never on Android: there is no tray, and Widgets would force a
# QApplication-based main (see main.cpp).
find_package(Qt6 COMPONENTS Widgets QUIET)
if(Qt6Widgets_FOUND AND NOT ANDROID AND NOT IOS)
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

# Sync is built into the app (VaultSyncEngine) — no bundled daemon binary.

# ---------------------------------------------------------------------------
# Install / deploy
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
if(NOT ANDROID)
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
    file(TO_CMAKE_PATH "${Qt6_DIR}/../../../bin" _qt_bindir)
    get_filename_component(_qt_bindir "${_qt_bindir}" ABSOLUTE)
    # OpenSSL TLS backend plugin (windeployqt only deploys Schannel +
    # certonly on Windows; AetherGuard forces the OpenSSL backend at
    # runtime for client-certificate support — see main.cpp). Its
    # libssl/libcrypto imports are then deployed by the objdump step.
    foreach(_tls_dir IN ITEMS
            "${Qt6_DIR}/../../../share/qt6/plugins/tls"
            "${Qt6_DIR}/../../../lib/qt6/plugins/tls")
        if(EXISTS "${_tls_dir}/qopensslbackend.dll")
            add_custom_command(TARGET aetherguard POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_tls_dir}/qopensslbackend.dll"
                        "$<TARGET_FILE_DIR:aetherguard>/tls/qopensslbackend.dll"
                COMMENT "Deploying OpenSSL TLS backend plugin")
            break()
        endif()
    endforeach()
    # The OpenSSL backend dlopens libssl/libcrypto at runtime (no import
    # table entries), so ship them explicitly — whichever version exists.
    foreach(_ssldll IN ITEMS libssl-3-x64.dll libcrypto-3-x64.dll
                              libssl-4-x64.dll libcrypto-4-x64.dll
                              libssl-3.dll libcrypto-3.dll)
        if(EXISTS "${_qt_bindir}/${_ssldll}")
            add_custom_command(TARGET aetherguard POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_qt_bindir}/${_ssldll}"
                        "$<TARGET_FILE_DIR:aetherguard>/${_ssldll}"
                COMMENT "Deploying OpenSSL runtime ${_ssldll}")
        endif()
    endforeach()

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
endif() # NOT ANDROID

if(NOT ANDROID)
    include(CPack)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    add_executable(aetherguard_tests tests/tst_aetherguard.cpp)
    target_link_libraries(aetherguard_tests PRIVATE aetherguard_core Qt6::Test)
    # Lets tests open committed fixtures (tests/fixtures/*.agvault)
    # regardless of the build/test working directory.
    target_compile_definitions(aetherguard_tests PRIVATE
        AETHERGUARD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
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
