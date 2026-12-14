# DeployRuntimeDeps.cmake — copy every non-system DLL that the deployed
# executables/plugins depend on (found via `ldd`) next to the executable.
#
# Required variables:
#   EXE         main executable to start from
#   DEST_DIR    directory to copy DLLs into (the exe's folder)
#   SEARCH_DIR  directory ldd should prefer (e.g. the MSYS2 ucrt64/bin)
#
# windeployqt/windeployqt-style tools only know Qt's own modules; MSYS2
# Qt builds link third-party libraries (zstd, icu, freetype, pcre2, ...)
# whose DLLs must be shipped explicitly or the app fails with
# STATUS_DLL_NOT_FOUND (0xC0000135) on end-user machines.

if(NOT EXE OR NOT DEST_DIR)
    message(FATAL_ERROR "DeployRuntimeDeps: EXE and DEST_DIR are required")
endif()

if(SEARCH_DIR)
    file(TO_CMAKE_PATH "${SEARCH_DIR}" SEARCH_DIR)
    set(ENV{PATH} "${SEARCH_DIR};$ENV{PATH}")
endif()

set(_seen "")
set(_queue "${EXE}")
list(APPEND _seen "${EXE}")

# Also process every DLL already deployed next to the exe (plugins etc.).
file(GLOB_RECURSE _deployed_dlls "${DEST_DIR}/*.dll")
foreach(_f IN LISTS _deployed_dlls)
    list(APPEND _queue "${_f}")
    list(APPEND _seen "${_f}")
endforeach()

while(_queue)
    list(GET _queue 0 _current)
    list(POP_FRONT _queue)

    execute_process(
        COMMAND ldd "${_current}"
        OUTPUT_VARIABLE _out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REPLACE "\r\n" ";" _out "${_out}")
    string(REPLACE "\n" ";" _out "${_out}")
    string(REPLACE "\r" ";" _out "${_out}")

    foreach(_line IN LISTS _out)
        # Format: "\tname.dll => /c/path/name.dll (0x...)" (MSYS2 ldd style)
        if(_line MATCHES "=>[ \t]*([^ \t(]+\\.dll)")
            set(_path "${CMAKE_MATCH_1}")
            # MSYS2 path /c/foo -> C:/foo so Windows APIs can open it.
            string(REGEX REPLACE "^/([A-Za-z])/" "\\1:/" _path "${_path}")
            # MSYS2-rooted paths (/ucrt64/bin/...) -> <msys2-root>/ucrt64/...
            if(_path MATCHES "^/(ucrt64|mingw64|clang64|usr)/" AND SEARCH_DIR)
                get_filename_component(_env_dir "${SEARCH_DIR}" DIRECTORY)
                get_filename_component(_msys_root "${_env_dir}" DIRECTORY)
                set(_path "${_msys_root}${_path}")
            endif()
            file(TO_CMAKE_PATH "${_path}" _path)
            string(TOLOWER "${_path}" _lower)
            set(_is_system FALSE)
            if(_lower MATCHES "^c:/windows/")
                set(_is_system TRUE)
            endif()
            if(NOT _is_system AND EXISTS "${_path}")
                get_filename_component(_name "${_path}" NAME)
                set(_dest "${DEST_DIR}/${_name}")
                if(NOT EXISTS "${_dest}")
                    file(COPY_FILE "${_path}" "${_dest}" ONLY_IF_DIFFERENT)
                    message(STATUS "DeployRuntimeDeps: ${_name}")
                endif()
                # Recurse into newly found libraries.
                if(NOT "${_path}" IN_LIST _seen AND NOT _path STREQUAL _current)
                    list(APPEND _seen "${_path}")
                    list(APPEND _queue "${_path}")
                endif()
            endif()
        endif()
    endforeach()
endwhile()
