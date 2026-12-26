# telemetry_program(<target> [CONNECTION <file.qml>...])
#
# What a program for a device needs beside a usual Qt project, in one line after its
# qt_add_qml_module(). May still change. MIT.
#
#   qt_add_executable(thermostat main.cpp)
#   qt_add_qml_module(thermostat URI Thermostat QML_FILES Main.qml)
#   target_link_libraries(thermostat PRIVATE TelemetryUX::qml)
#   telemetry_program(thermostat CONNECTION Device.qml)
#
# CONNECTION: the files with `pragma Singleton` that hold a TelemetrySession, one for each
# device. They join the program's QML module here, and Qt is told that they are singletons,
# which the pragma alone does not do: the program would build and find no Device.
#
# In a Debug build QML can be debugged and previewed (QT_QML_DEBUG). In any other a program
# on Windows has no console window beside its own.
#
# The device's description in the project, device/descriptor.bin, is optional: with it the program
# has the types of that device and works with only its firmware. It is this line that calls the SDK's
# telemetry_device_types(): a project that has this one need not write that one too.
include_guard(GLOBAL)

function(telemetry_program target)
    cmake_parse_arguments(PARSE_ARGV 1 _program "" "" "CONNECTION")
    if(_program_UNPARSED_ARGUMENTS OR _program_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "telemetry_program(${target}): not understood: ${_program_UNPARSED_ARGUMENTS}"
            "${_program_KEYWORDS_MISSING_VALUES}. It takes: telemetry_program(${target} CONNECTION Device.qml)")
    endif()
    if(NOT TARGET ${target})
        message(FATAL_ERROR "telemetry_program(${target}): there is no such program yet. The line goes after "
            "qt_add_executable(${target} ...) and qt_add_qml_module(${target} ...)")
    endif()
    get_target_property(_module ${target} QT_QML_MODULE_URI)
    if(NOT _module)
        message(FATAL_ERROR "telemetry_program(${target}): the program has no QML module yet. The line goes after "
            "qt_add_qml_module(${target} URI ... QML_FILES Main.qml)")
    endif()
    get_target_property(_files ${target} QT_QML_MODULE_QML_FILES)
    foreach(_file IN LISTS _program_CONNECTION)
        cmake_path(ABSOLUTE_PATH _file NORMALIZE OUTPUT_VARIABLE _path)
        if(NOT EXISTS "${_path}")
            message(FATAL_ERROR "telemetry_program(${target} CONNECTION ${_file}): there is no file ${_path}")
        endif()
        if("${_path}" IN_LIST _files)
            message(FATAL_ERROR "telemetry_program(${target} CONNECTION ${_file}): the file is named twice. "
                "Take it out of QML_FILES of qt_add_qml_module(${target} ...): this line puts it there")
        endif()
        _telemetry_program_pragma("${_path}" _singleton)
        if(NOT _singleton)
            message(FATAL_ERROR "telemetry_program(${target} CONNECTION ${_file}): the file has no line "
                "`pragma Singleton`. Put it on top of ${_file}: one connection for the whole program")
        endif()
        set_source_files_properties("${_file}" PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
        qt_target_qml_sources(${target} QML_FILES "${_file}")
    endforeach()
    # After the project's own lines: files may be added below this one.
    cmake_language(EVAL CODE "cmake_language(DEFER CALL _telemetry_program_singletons [[${target}]])")

    target_compile_definitions(${target} PRIVATE "$<$<CONFIG:Debug>:QT_QML_DEBUG>")
    set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE "$<NOT:$<CONFIG:Debug>>")
    # Without a description it makes nothing, asks for nothing and says so. With one it also holds
    # the names in the program's QML, C++ and JavaScript against it.
    # They are made where the program is.
    get_target_property(_folder ${target} SOURCE_DIR)
    if(_folder STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        telemetry_device_types(${target})
    elseif(EXISTS "${_folder}/device/descriptor.bin")
        message(FATAL_ERROR "telemetry_program(${target}): the types of its device, "
            "${_folder}/device/descriptor.bin, are made where the program is. Put this line into "
            "${_folder}/CMakeLists.txt")
    endif()
endfunction()

# Whether a QML file says `pragma Singleton`.
function(_telemetry_program_pragma file result)
    file(STRINGS "${file}" _said REGEX "^[ \t]*pragma[ \t]+Singleton" LIMIT_COUNT 1)
    if(_said)
        set(${result} TRUE PARENT_SCOPE)
    else()
        set(${result} FALSE PARENT_SCOPE)
    endif()
endfunction()

# A singleton Qt was not told of builds, and is not there when the program runs.
function(_telemetry_program_singletons target)
    get_target_property(_files ${target} QT_QML_MODULE_QML_FILES)
    foreach(_file IN LISTS _files)
        # One that the build makes is not there yet.
        if(NOT EXISTS "${_file}")
            continue()
        endif()
        get_source_file_property(_told "${_file}" QT_QML_SINGLETON_TYPE)
        _telemetry_program_pragma("${_file}" _singleton)
        if(_singleton AND NOT _told)
            cmake_path(GET _file FILENAME _name)
            message(FATAL_ERROR "${_name} says `pragma Singleton`, and Qt has to be told so too. Take it out of QML_FILES "
                "and write: telemetry_program(${target} CONNECTION ${_name})")
        endif()
    endforeach()
endfunction()
