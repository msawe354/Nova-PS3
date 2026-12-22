# Протокол открытой проверки

## Историческая проверка базовой версии

**Исходное дерево:** `54b356c` (копирайт/игра не перепроверялись). Linux x86-64, GNU C++ 14.2.0, Release, Ninja, software Vulkan (lavapipe), Khronos validation, Node, Git, FFmpeg и FFprobe.

1. Начать с чистой рабочей копии. Нужны CMake 3.20+, C++23, Ninja, заголовки Vulkan-Hpp, доступный ICD/loader и validation layer. В Linux без SDK по умолчанию добавить к configure `-DNOVA_VULKAN_HEADERS=/path/to/include`. Настройте обнаружение ICD и validation в системе.
2. Собрать и протестировать:

   ```sh
   cmake -S . -B build/audit -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DNOVA_BENCHMARKS=ON -DNOVA_VULKAN_TESTS=ON -DNOVA_FFMPEG_TESTS=ON
   cmake --build build/audit --parallel 3
   VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation ctest --test-dir build/audit --output-on-failure
   ```

3. Результат этого прогона: **57 зарегистрировано, 57 прошло, 0 упало**, 14,11 с. Включены mpeg_ffmpeg_reference, rsx_open_menu, rsx_guest_pacing, vulkan_batch_readback, vulkan_readback. Полный список конкретной сборки: `ctest --test-dir build/audit -N`. Количество зависит от флагов, инструментов и платформы; время не является порогом CI.
4. Проверки используют генерируемые фикстуры, headless readback и внешнее сравнение открытого видео. Не проверялись физический геймпад, звук динамиков, презентация окна Windows, коммерческая игра или её FPS. Результаты микрозамеров: [PERFORMANCE](PERFORMANCE.md).

## Интеграционная проверка PPU и RSX

На чистой базе `54b356c` объединены ровно три среза: аудит `0ae9d1f`, раздельные уравнения смешивания RSX `e9eaf4a` и арифметика PPU XER `3d2c70d`. При настройках Release из примера выше (Linux x86-64, GCC 14.2, lavapipe, Khronos validation, FFmpeg/FFprobe 7.1.6) общий прогон прошёл **58 из 58 тестов, 0 ошибок тестов, 14,06 с**. В числе проверок: `ppu_xer`, `differential`, `vulkan_batch_readback`, `vulkan_readback`, `mpeg_ffmpeg_reference` и `rsx_open_menu`. Время относится только к этому прогону.

Входы сгенерированы тестами. Это не запуск God of War III, не замер игровых FPS и не проверка на Windows.
