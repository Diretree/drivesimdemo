# Деревья Tevy

Источник: [Tevy](https://tevy.dev/docs), лицензия моделей и текстур
[CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).

| Модель | Исходный файл | SHA-256 исходника |
|---|---|---|
| [Lombardy Poplar](https://tevy.dev/models/lombardy-poplar) | [v1 LOD1](https://tevy.dev/models/lombardy-poplar/v1/lod1.glb) | `f86078b0d9442b084060c38dc1bb4a85bfb6b88e6df6afb3f6d40cc677c948ad` |
| [Silver Birch](https://tevy.dev/models/silver-birch) | [v1 LOD1](https://tevy.dev/models/silver-birch/v1/lod1.glb) | `ba9ccd03ba2d0ad21f82eb6fd9934712822946b6c869069a17f3d5580b7ddedc` |
| Lombardy Poplar | [v1 LOD2](https://tevy.dev/models/lombardy-poplar/v1/lod2.glb) | `cb3b4c4286d4168c368988e97595bf6b04e0a99a570060d1593c30b8f29c6915` |
| Silver Birch | [v1 LOD2](https://tevy.dev/models/silver-birch/v1/lod2.glb) | `a6ae6b4384feeb955fdd5e23d21fa5d1feb821ddda1dd1d95892b82a1728bb92` |

В `*-wood.dsmesh` объединены ствол и ветви, в `*-leaves.dsmesh` добавлены
обратные треугольники для двусторонней листвы. Применены преобразования
узлов, отражена ось Z, изменён порядок индексов. PNG — базовые цвета
из KTX2, у листьев сохранена альфа. Карты нормалей, цвета вершин и
атрибут `_WIND` не переносились. Ветер задаёт общий шейдер игры.
С 200 м используется геометрия LOD2 с общими для обоих уровней текстурами LOD1.

Разовая конвертация: meshoptimizer 1.3.0, Basis Universal из three 0.186.1,
pngjs 7.0.0. Для сборки и запуска игры эти инструменты не нужны.
