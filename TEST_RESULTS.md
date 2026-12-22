# Протокол открытой проверки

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

**Следующий диагностический этап** (без изменений ядра): `paired_frame_runs` добавляет проверку построения пар/агрегатов и отбраковки непригодных образцов. На том же стенде полный CTest: **58/58**, 14,47 с. Отдельно прогнан CLI на одном бинарнике в ролях A и B: два успешных конечных запуска, шесть успешных измерительных окон (три пары).

## Воспроизводимый проход ASan и UBSan

В Linux с GCC/Clang, Ninja и Vulkan-Hpp (нужен для компоновки nova_core) можно отдельно проверить 12 открытых сценариев:

```sh
cmake --preset linux-asan-ubsan
cmake --build --preset linux-asan-ubsan
ctest --preset linux-asan-ubsan
```

При нестандартном SDK добавьте к первой команде `-DNOVA_VULKAN_HEADERS=/path/to/include`. Пресет не использует диск игры и не измеряет производительность. Он собирает C++ Debug с `-fsanitize=address,undefined`: PPU, VMX, SPU integer, списки MFC, потоки, диалоги, callbacks, геймпад, SaveData, трофеи, MPEG-2 PS/AU. Для UB первый отчёт останавливает тест. По умолчанию не отключаем проверку утечек. В конкретной песочнице без поддержки LSan используйте `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1 ctest --preset linux-asan-ubsan` и явно указывайте, что утечки не проверены. Это не ThreadSanitizer и не тест аппаратного GPU.

Срез ядра cde4cda: GCC 14.2.0, Linux x86-64, Debug. Две проверки одного набора (прямой CTest и через пресет): 12/12 за 0,15 с и 12/12 за 0,17 с, без отчётов ASan/UBSan; `detect_leaks=0`. Эти проверки не заменяют полный Release CTest.
