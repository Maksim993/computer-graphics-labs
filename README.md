# Компьютерная графика · лабораторные работы №1–4

Вариант 1 — куб. Четыре самостоятельных проекта на C++ и Vulkan.

| Папка | Лабораторная работа | Исполняемый файл |
| --- | --- | --- |
| lab1 | Основы 3D-графики | vulkan-starter-app.exe |
| lab2 | Камера и освещение | CG_Lab2_Cube.exe |
| lab3 | Текстурирование | CG_Lab3_Texturing.exe |
| lab4 | Наложение теней | CG_Lab4_Shadows.exe |

[Общий отчёт со снимками](309_Андреев_Лаб1-4.pdf).

## Сборка и запуск в Git Bash

Понадобятся CMake 3.20 или новее, Visual Studio 2022 с компонентом Desktop development with C++, Vulkan SDK с компилятором glslc и видеодрайвер с поддержкой Vulkan. Для lab4 требуется Vulkan 1.3 с поддержкой Dynamic Rendering.

Откройте Git Bash в корне клонированного репозитория и укажите фактические пути к Vulkan SDK и CMake. Пример сборки lab4:

```bash
export VULKAN_SDK='D:/Other_for_study/Vulkan'
export PATH="/d/Other_for_study/Vulkan/Bin:/c/Program Files/CMake/bin:$PATH"

cd lab4
cmake --preset msvc-debug
cmake --build build-debug --config Debug --parallel
./build-debug/Debug/CG_Lab4_Shadows.exe
```

Для другой работы перейдите в её папку из корня репозитория, повторите команды CMake и подставьте имя исполняемого файла из таблицы. Запускайте программу из папки выбранной работы.
