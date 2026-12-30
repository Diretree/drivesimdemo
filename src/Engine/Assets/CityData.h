#pragma once

// Загрузчик данных квартала: assets/city/block.json (формат dsim-city-block v1).
//
// Файл готовит tools/osm_to_block.py из данных OpenStreetMap (лицензия ODbL):
// здания (кольца footprint + высоты), зелёные зоны, бульвар Кулибина, дорожки,
// скамейки. Все координаты — в метрах локальной системы квартала:
// x = восток, z = север, y = вверх, начало — центр квартала (meta.origin).
//
// Загрузчик только разбирает данные в простые структуры (без GPU). Генерацию
// геометрии делают MeshFactory (CreatePrism / CreateRibbon / CreateFlatPolygon),
// а раскладку в сцену — игра (Game::BuildCityScene).
//
// Поля trees в формате пока нет в данных (деревьев в OSM на участке не
// обнаружено) — структуру не заводим; появится в данных — добавим.

#include <DirectXMath.h>

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace dsim {

// Здание: кольцо footprint в плоскости XZ (незамкнутое: последняя точка
// не дублирует первую; в XMFLOAT2 поле .x — восток, .y — север) и высота
// в метрах. height <= 0 — высота не задана в OSM: использовать
// CityBlock::defaultBuildingHeight.
struct CityBuilding
{
    struct Facade
    {
        struct Sign
        {
            std::string text, side;
            DirectX::XMFLOAT3 background {}, letters {};
            bool hasBackground = false, hasLetters = false;
        };
        std::string archetype, roofStyle, balconyPattern, groundFloor, treatment;
        DirectX::XMFLOAT3 wallPrimary {}, wallAccent {}, plinthColor {};
        bool hasWallPrimary = false, hasWallAccent = false, hasPlinthColor = false;
        std::vector<Sign> signs;
    };
    std::uint64_t id = 0;
    std::string name;
    std::vector<DirectX::XMFLOAT2> footprint;
    float height = 0.0f;
    std::string kind; // тип здания из OSM: apartments, retail, ...
    std::string material, series;
    Facade facade;
    // Входы OSM, привязанные к ближайшему ребру контура.
    struct Entrance { DirectX::XMFLOAT2 point; std::size_t edge; std::string flats; };
    std::vector<Entrance> entrances;
};

// Зелёная зона: парк или эстрада — плоский полигон в XZ-плоскости.
struct CityGreenArea
{
    std::uint64_t id = 0;
    std::vector<DirectX::XMFLOAT2> polygon;
    std::string kind; // park, bandstand
};

// Линия: бульвар или дорожка — ломаная в XZ-плоскости.
struct CityPolyline
{
    std::vector<DirectX::XMFLOAT2> points;
    std::string kind; // residential, footway, ...
    float width = 0;
    int lanes = 0; // 0 — без разметки
    bool oneWay = false;
    float passageWidth = 0; // проезд под жилыми этажами Кулибина, 6А
};

struct SignalApproach
{
    DirectX::XMFLOAT2 point, direction;
    float width, setback;
    bool oneWay, transverse;
};

// Скамейка: точка на бульваре (модель расставляет игра).
struct CityBench
{
    float x = 0.0f;
    float z = 0.0f;
};

struct CityStreetFurniture
{
    float x = 0.0f;
    float z = 0.0f;
    std::string kind;
};

// Все данные одного квартала + meta из файла.
struct CityBlock
{
    std::vector<CityBuilding> buildings;
    std::vector<CityGreenArea> greenAreas;
    std::vector<CityPolyline> boulevards;
    std::vector<CityPolyline> paths;
    std::vector<CityPolyline> roads;
    std::vector<SignalApproach> signals;
    std::vector<DirectX::XMFLOAT2> boundary;
    std::vector<CityBench> benches;
    std::vector<CityStreetFurniture> streetFurniture;

    // Высота для зданий без высоты в OSM (meta.defaultBuildingHeight).
    float defaultBuildingHeight = 15.0f;

    // Габариты данных квартала (meta.bounds): minX, minZ, maxX, maxZ в метрах.
    DirectX::XMFLOAT4 bounds { 0.0f, 0.0f, 0.0f, 0.0f };

    // Атрибуция «© OpenStreetMap contributors» — обязательное условие лицензии
    // ODbL (см. docs/ARCHITECTURE.md, решение #13). Хранится в meta файла.
    std::string copyright;
};

// Читает block.json с диска. При ошибке возвращает false и пишет причину
// в лог (файл не найден, неверный JSON, отсутствие обязательных полей).
// Исключения JSON-парсера ловятся внутри: вызывающий код их не получает.
[[nodiscard]] bool LoadCityBlock(const std::wstring& path, CityBlock& out);

} // namespace dsim
