# DeployRuntimeDeps.cmake — copy every non-system DLL that the deployed
# executables/plugins import, next to the executable.
#
# Required variables:
#   EXE         main executable to start from
#   DEST_DIR    directory to copy DLLs into (the exe's folder)
#   SEARCH_DIR  directory to resolve dependency DLLs from (ucrt64/bin)
#   OBJDUMP     path to objdump (from binutils, ships with GCC)
#
# Imports are read with `objdump -p` (native, fast, no shell-script or
# `make` dependencies like MSYS2's ldd.exe has). A dependency is copied
# only if it is found in DEST_DIR/<plugin dirs> or SEARCH_DIR; anything
# else is a Windows system DLL and is left to the OS.

if(NOT EXE OR NOT DEST_DIR)
    message(FATAL_ERROR "DeployRuntimeDeps: EXE and DEST_DIR are required")
endif()
if(NOT OBJDUMP)
    find_program(OBJDUMP NAMES objdump
                 HINTS "${SEARCH_DIR}" NO_CACHE)
endif()
if(NOT OBJDUMP)
    message(FATAL_ERROR "DeployRuntimeDeps: objdump not found (install binutils/gcc)")
endif()
file(TO_CMAKE_PATH "${DEST_DIR}" DEST_DIR)
if(SEARCH_DIR)
    file(TO_CMAKE_PATH "${SEARCH_DIR}" SEARCH_DIR)
    get_filename_component(SEARCH_DIR "${SEARCH_DIR}" ABSOLUTE)
endif()

# Resolve a DLL by (case-insensitive) name: already-deployed copy wins,
# then SEARCH_DIR. Returns empty for system DLLs.
function(resolve_dll name out)
    string(TOLOWER "${name}" _lname)
    if(EXISTS "${DEST_DIR}/${name}")
        set(${out} "${DEST_DIR}/${name}" PARENT_SCOPE)
        return()
    endif()
    if(SEARCH_DIR AND EXISTS "${SEARCH_DIR}/${name}")
        set(${out} "${SEARCH_DIR}/${name}" PARENT_SCOPE)
        return()
    endif()
    set(${out} "" PARENT_SCOPE)
endfunction()

set(_seen_lname "")
set(_queue "")
list(APPEND _queue "${EXE}")

# Also seed with DLLs already deployed next to the exe + standard plugin
# folders (NOT qml/** — QML modules' Qt deps are covered via the exe).
file(GLOB _root_dlls "${DEST_DIR}/*.dll")
list(APPEND _queue ${_root_dlls})
foreach(_d IN ITEMS platforms styles imageformats iconengines tls networkinformation)
    file(GLOB _plugin_dlls "${DEST_DIR}/${_d}/*.dll")
    list(APPEND _queue ${_plugin_dlls})
endforeach()

while(_queue)
    list(GET _queue 0 _current)
    list(POP_FRONT _queue)
    get_filename_component(_cur_name "${_current}" NAME)
    string(TOLOWER "${_cur_name}" _cur_lname)
    if(_cur_lname IN_LIST _seen_lname)
        continue()
    endif()
    list(APPEND _seen_lname "${_cur_lname}")

    execute_process(
        COMMAND "${OBJDUMP}" -p "${_current}"
        OUTPUT_VARIABLE _out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REPLACE "\r\n" ";" _out "${_out}")
    string(REPLACE "\n" ";" _out "${_out}")
    string(REPLACE "\r" ";" _out "${_out}")
    foreach(_line IN LISTS _out)
        if(_line MATCHES "DLL Name:[ \t]*([^ \t\r\n]+\\.dll)")
            set(_dep "${CMAKE_MATCH_1}")
            string(TOLOWER "${_dep}" _dep_lower)
            if(_dep_lower IN_LIST _seen_lname)
                continue()
            endif()
            resolve_dll("${_dep}" _resolved)
            if(_resolved)
                get_filename_component(_dep_name "${_resolved}" NAME)
                set(_dest "${DEST_DIR}/${_dep_name}")
                if(NOT EXISTS "${_dest}")
                    file(COPY_FILE "${_resolved}" "${_dest}" ONLY_IF_DIFFERENT)
                    message(STATUS "DeployRuntimeDeps: ${_dep_name}")
                endif()
                list(APPEND _queue "${_resolved}")
            endif()
        endif()
    endforeach()
endwhile()
