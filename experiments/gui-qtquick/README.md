# Qt Quick GUI prototype

Qt Quick/QML + C++ 原型。

## Build

Requirements: Qt 6.8 Core, Gui, Qml, Quick, QuickControls2; CMake 3.21 or newer; C++17 compiler.

    cmake -S experiments/gui-qtquick -B experiments/gui-qtquick/cmake-build -DCMAKE_BUILD_TYPE=Release
    cmake --build experiments/gui-qtquick/cmake-build --parallel
    experiments/gui-qtquick/cmake-build/gui_qtquick_poc --self-test

## Measurement notes

Numeric data is recorded in the metrics JSON files.
