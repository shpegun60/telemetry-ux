#!/usr/bin/env python3
"""What a program of one's own has for its connection and its first window, over the
installed packages; and what telemetry_program() refuses, in words. MIT."""
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / 'support'))
from installed import Installed

PROJECT = '''cmake_minimum_required(VERSION 3.25)
project(Slip LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(Qt6 6.12 REQUIRED COMPONENTS Quick QuickControls2)
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS qml)
qt_standard_project_setup(REQUIRES 6.12)
qt_add_executable(slip main.cpp)
{lines}
target_link_libraries(slip PRIVATE TelemetryUX::qml)
'''
MODULE = 'qt_add_qml_module(slip URI Slip QML_FILES {files})\n'
LINE = 'telemetry_program(slip CONNECTION {files})'
ELSEWHERE = ('file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/other/CMakeLists.txt" "telemetry_program(slip)\\n")\n'
             'add_subdirectory("${CMAKE_CURRENT_BINARY_DIR}/other" other-build)')
FILES = {
    'main.cpp': 'int main() {}\n',
    'Main.qml': 'import QtQuick\nItem {}\n',
    'Device.qml': '// The connection. MIT.\npragma Singleton\nimport Telemetry\nTelemetrySession {}\n',
    'Hall.qml': 'pragma Singleton\nimport Telemetry\nTelemetrySession {}\n',
    'Plain.qml': 'import Telemetry\nTelemetrySession {}\n',
}
# What is written, and what the person is told; None: it is right.
CASES = {
    'right': (MODULE.format(files='Main.qml') + LINE.format(files='Device.qml Hall.qml'), None),
    'no connection': (MODULE.format(files='Main.qml') + 'telemetry_program(slip)', None),
    'before the module': (LINE.format(files='Device.qml') + '\n' + MODULE.format(files='Main.qml'),
                          'the program has no QML module yet. The line goes after'),
    'another name': (MODULE.format(files='Main.qml') + 'telemetry_program(slop CONNECTION Device.qml)',
                     'there is no such program yet. The line goes after'),
    'no such file': (MODULE.format(files='Main.qml') + LINE.format(files='Devise.qml'), 'there is no file'),
    'no pragma': (MODULE.format(files='Main.qml') + LINE.format(files='Plain.qml'), 'the file has no line `pragma Singleton`'),
    'named twice': (MODULE.format(files='Main.qml Device.qml') + LINE.format(files='Device.qml'), 'the file is named twice'),
    'Qt not told': (MODULE.format(files='Main.qml Device.qml') + 'telemetry_program(slip)',
                    'Device.qml says `pragma Singleton`, and Qt has to be told so too'),
    'one not told': (MODULE.format(files='Main.qml Hall.qml') + LINE.format(files='Device.qml'), 'telemetry_program(slip CONNECTION Hall.qml)'),
    'made by the build': ('add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/Colours.qml"\n'
                          '    COMMAND "${CMAKE_COMMAND}" -E copy "${CMAKE_CURRENT_SOURCE_DIR}/Main.qml" "${CMAKE_CURRENT_BINARY_DIR}/Colours.qml")\n'
                          'set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/Colours.qml" PROPERTIES QT_RESOURCE_ALIAS Colours.qml)\n'
                          + MODULE.format(files='Main.qml "${CMAKE_CURRENT_BINARY_DIR}/Colours.qml"') + LINE.format(files='Device.qml'), None),
    # As a project that lists its programs above their folders may write it.
    'from another folder': (MODULE.format(files='Main.qml') + ELSEWHERE, None),
    'from another, with types': (MODULE.format(files='Main.qml')
                                 + 'file(WRITE "${CMAKE_CURRENT_SOURCE_DIR}/device/descriptor.bin" "TDS3")\n' + ELSEWHERE,
                                 'telemetry_program(slip): the types of its device'),
    'a slip': (MODULE.format(files='Main.qml') + 'telemetry_program(slip Device.qml)', 'not understood: Device.qml'),
}


def refusals(check):
    for number, (name, (lines, words)) in enumerate(CASES.items()):
        project = check.out / f'slip{number}'
        project.mkdir()
        for file, text in FILES.items():
            (project / file).write_text(text, encoding='utf8')
        (project / 'CMakeLists.txt').write_text(PROJECT.format(lines=lines), encoding='utf8')
        command = [check.cmake, '-S', project, '-B', project / 'build', *check.flags]
        try:
            said = check.run(f'slip{number}-configure', command)
        except RuntimeError as error:
            said = str(error)
            if words is None:
                raise
        else:
            if words is not None:
                raise RuntimeError(f'telemetry_program(), {name}: nothing was said')
        # CMake wraps what it says.
        if words is not None and words not in ' '.join(said.split()):
            raise RuntimeError(f'telemetry_program(), {name}: not said {words!r}:\n{said}')
    # Both are singletons for Qt, or the program finds none.
    qmldir = (check.out / 'slip0/build/Slip/qmldir').read_text(encoding='utf8')
    for file in ('Device', 'Hall'):
        if f'singleton {file} ' not in qmldir:
            raise RuntimeError(f'{file}.qml is no singleton of the program:\n{qmldir}')
    print(f'telemetry_program(): {len(CASES)} cases', flush=True)


with Installed(__doc__) as check:
    refusals(check)
    check.build('check', HERE)
    check.run_scenarios('check', 'telemetry_qml_program_check', 'Qml program', 300, timeout=180)
