# Лабораторная №3 — текстурирование (Vulkan)

Проект на основе лабораторной №2. На сцене куб и плоская подставка. Подставка — второй объект для демонстрации отдельной текстуры и смещения в dynamic uniform buffer; физика и столкновения заданием не предусмотрены. При исходных настройках она расположена ниже траектории куба. Сохранены камера, преобразования, анимация, освещение Блинна–Фонга и управление источниками света через ImGui.

## Сборка из Git Bash в VS Code

Откройте Git Bash в корне `lab3` и выполните:

```bash
export VULKAN_SDK='D:/Other_for_study/Vulkan'
export PATH="/d/Other_for_study/Vulkan/Bin:/c/Program Files/CMake/bin:$PATH"
cmake --preset msvc-debug
cmake --build build-debug --config Debug --parallel
./build-debug/Debug/CG_Lab3_Texturing.exe
```

Требуются Visual Studio 2022 с Desktop development with C++, CMake 3.20+ и Vulkan SDK с `glslc`. Запускайте программу из корня проекта: изображения читаются из относительной папки `textures/`.

## Демонстрация

В панели Material выберите текстуру куба и подставки. Доступны Bricks, Wood и Circuit. У Circuit есть отдельные карты блика и свечения; у остальных используются чёрные карты 1×1. Включите Animated sampling (cube), затем измените Distortion и Effect speed. Чтобы эффект было проще рассмотреть, остановите обычную анимацию кнопкой Pause. Остальные элементы камеры, освещения и анимации сохранены из лабораторной №2.

## Как устроено

UV задаются отдельно для каждой грани куба. `stb_image` загружает PNG; staging buffer переносит пиксели в `VkImage` в памяти GPU. Аналогично вершинные и индексные данные копируются в буферы GPU. Для куба и подставки используется один dynamic uniform buffer с выровненными структурами `ModelData`; при рисовании выбирается нужное смещение. У каждой из трёх текстур свой descriptor set с dynamic uniform buffer, альбедо, specular и emissive картами. Набор сцены содержит камеру и источники света. Push constants передают только параметры анимированного сэмплирования.

Ключевые функции находятся в `source/application.cpp`: `generateCube`, `createBufferWithData`, `createTexturePixels`, `createTextures`, `createDescriptors`, `createPipeline`, `initialize`, `render`, `destroyResources`. Расчёт освещения и выборка текстур — в `shaders/cube.frag`.
