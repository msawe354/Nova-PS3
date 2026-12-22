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

## Проверка парного измерителя в ветке аудита

**Следующий диагностический этап** (без изменений ядра): `paired_frame_runs` добавляет проверку построения пар/агрегатов и отбраковки непригодных образцов. На том же стенде полный CTest: **58/58**, 14,47 с. Отдельно прогнан CLI на одном бинарнике в ролях A и B: два успешных конечных запуска, шесть успешных измерительных окон (три пары).

## Интеграция четырёх направлений

База `79d6f2d`; проверенные срезы: PPU/JIT `fadc0e1`, текстуры RSX `4a6d622`, измерения `5d38f46`, MPEG-2 `a30a1d4`. Результаты ниже относятся к их совместной сборке, а не к отдельным веткам.

* **Полная конфигурация**: Linux x86-64, GCC 14.2, Release/Ninja, программный Vulkan lavapipe с Khronos validation. К команде конфигурации выше добавлено `-DNOVA_MPEG2_DECODE=ON`; `NOVA_FFMPEG_TESTS` и `NOVA_VULKAN_TESTS` также включены. Использованы libavcodec 61.19.101, libavutil 59.39.100 и FFmpeg/FFprobe 7.1.6. **63/63** теста прошли за 14,97 с, включая `ppu_rotate`, `ppu_jit_constants`, `paired_frame_runs`, `rsx_texture_reuse`, GPU readback и `mpeg2_native_reference`. Для открытого ролика (25 кадров, 98×66) YUV420p сравнивается побайтно с внешним оракулом, в том числе при записи через мост гостевой памяти.
* **Штатная конфигурация**: новый каталог сборки с опциональными переключателями по умолчанию (OFF). Собраны `nova` и `elf_tests`; **3/3** проверки (`cli_help`, `elf`, `self_boot` с собственным незашифрованным тестовым входом) прошли за 0,24 с, гостевой выход 42. У исполняемого файла нет динамических зависимостей libavcodec/libavutil.

Это открытые тесты, не меню, ролик или FPS God of War III. Гостевая регистрация импортов cellVdec, очередь команд и обратные вызовы этим прогоном не подтверждены.
