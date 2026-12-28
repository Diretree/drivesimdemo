#include "CityData.h"

#include <Engine/Core/Log.h>

#include <nlohmann/json.hpp>

#include <cmath>
#include <format>
#include <fstream>
#include <sstream>

namespace dsim {
namespace {

// Читает точку [x, z] из JSON-массива. Формат файла задаёт tools/osm_to_block.py;
// если формат нарушен — false (вызывающий код решит: пропустить элемент или
// прервать загрузку).
bool ReadPoint(const nlohmann::json& item, DirectX::XMFLOAT2& out)
{
    if (!item.is_array() || item.size() < 2 ||
        !item[0].is_number() || !item[1].is_number()) {
        return false;
    }
    out = DirectX::XMFLOAT2 { item[0].get<float>(), item[1].get<float>() };
    return true;
}

// Читает ломаную: массив точек [x, z]. Минимум 2 точки — иначе ломаная вырождена.
bool ReadPolyline(const nlohmann::json& array,
                  std::vector<DirectX::XMFLOAT2>& out)
{
    if (!array.is_array() || array.size() < 2) {
        return false;
    }
    std::vector<DirectX::XMFLOAT2> points;
    points.reserve(array.size());
    for (const auto& item : array) {
        DirectX::XMFLOAT2 point {};
        if (!ReadPoint(item, point)) {
            return false;
        }
        points.push_back(point);
    }
    out = std::move(points);
    return true;
}

// Необязательная строка: ключа может не быть (или он не строка) — тогда пусто.
std::string OptionalString(const nlohmann::json& object, const char* key)
{
    if (object.contains(key) && object[key].is_string()) {
        return object[key].get<std::string>();
    }
    return {};
}

// Необязательное число со значением по умолчанию. Учитывает null:
// у зданий без высоты в OSM поле height записано как null.
float OptionalNumber(const nlohmann::json& object, const char* key,
                     float defaultValue)
{
    if (object.contains(key) && object[key].is_number()) {
        return object[key].get<float>();
    }
    return defaultValue;
}

} // namespace

bool LoadCityBlock(const std::wstring& path, CityBlock& out)
{
    // Читаем файл как бинарный: JSON в UTF-8, не зависим от кодовой страницы
    // системы. Wide-путь поддерживается MSVC-диалектом std::ifstream.
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        LogWrite(LogLevel::Error, "City: cannot open " + ToUtf8(path));
        return false;
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    const std::string text = buffer.str();

    nlohmann::json root;
    try {
        root = nlohmann::json::parse(text);
    } catch (const nlohmann::json::parse_error& error) {
        LogWrite(LogLevel::Error,
                 std::format("City: invalid JSON in {}: {}", ToUtf8(path),
                             error.what()));
        return false;
    }

    if (!root.is_object()) {
        LogWrite(LogLevel::Error, "City: root is not a JSON object");
        return false;
    }

    try {
        // --- meta: высота по умолчанию, габариты, атрибуция ---
        const auto meta = root.contains("meta")
            ? root["meta"] : nlohmann::json::object();
        out.defaultBuildingHeight =
            OptionalNumber(meta, "defaultBuildingHeight", 15.0f);
        out.copyright = OptionalString(meta, "copyright");
        if (meta.contains("bounds")) {
            const auto& bounds = meta["bounds"];
            out.bounds = {
                OptionalNumber(bounds, "minX", 0.0f),
                OptionalNumber(bounds, "minZ", 0.0f),
                OptionalNumber(bounds, "maxX", 0.0f),
                OptionalNumber(bounds, "maxZ", 0.0f),
            };
        }

        // --- здания: обязательный раздел ---
        if (!root.contains("buildings") || !root["buildings"].is_array()) {
            LogWrite(LogLevel::Error, "City: missing 'buildings' array");
            return false;
        }
        for (const auto& item : root["buildings"]) {
            CityBuilding building;
            building.id = item.value("id", std::uint64_t{});
            building.name = OptionalString(item, "name");
            building.kind = OptionalString(item, "kind");
            building.material = OptionalString(item, "material");
            building.series = OptionalString(item, "series");
            building.height = OptionalNumber(item, "height", 0.0f);
            if (!ReadPolyline(item.contains("footprint")
                                  ? item["footprint"]
                                  : nlohmann::json::array(),
                              building.footprint)) {
                LogWrite(LogLevel::Warn,
                         "City: building with bad footprint skipped");
                continue;
            }
            out.buildings.push_back(std::move(building));
        }

        // --- линии (бульвары, дорожки): универсальный обработчик ---
        auto readPolylines = [](const nlohmann::json& source, const char* key,
                                std::vector<CityPolyline>& destination) {
            if (!source.contains(key) || !source[key].is_array()) {
                return;
            }
            for (const auto& item : source[key]) {
                CityPolyline line;
                line.kind = OptionalString(item, "kind");
                line.width = OptionalNumber(item, "width", 0);
                line.lanes = item.value("lanes", 0);
                line.oneWay = item.value("oneWay", false);
                line.passageWidth = OptionalNumber(item, "passageWidth", 0);
                if (!ReadPolyline(item.contains("points")
                                      ? item["points"]
                                      : nlohmann::json::array(),
                                  line.points)) {
                    LogWrite(LogLevel::Warn,
                             std::format("City: {} with bad points skipped", key));
                    continue;
                }
                destination.push_back(std::move(line));
            }
        };
        readPolylines(root, "boulevards", out.boulevards);
        readPolylines(root, "paths", out.paths);
        readPolylines(root, "roads", out.roads);
        if (!out.roads.empty()) {
            if (!ReadPolyline(root.at("boundary"), out.boundary) || out.boundary.size() < 3) return false;
            for (const auto& item : root.at("signals")) {
                SignalApproach s {};
                if (!ReadPoint(item.at("point"), s.point) || !ReadPoint(item.at("direction"), s.direction))
                    return false;
                s.width = item.at("width").get<float>();
                s.setback = item.at("setback").get<float>();
                s.oneWay = item.value("oneWay", false);
                s.transverse = item.value("transverse", false);
                out.signals.push_back(s);
            }
        }

        // --- зелёные зоны ---
        if (root.contains("greenAreas") && root["greenAreas"].is_array()) {
            for (const auto& item : root["greenAreas"]) {
                CityGreenArea area;
                area.id = item.value("id", std::uint64_t{});
                area.kind = OptionalString(item, "kind");
                if (!ReadPolyline(item.contains("polygon")
                                      ? item["polygon"]
                                      : nlohmann::json::array(),
                                  area.polygon)) {
                    LogWrite(LogLevel::Warn,
                             "City: green area with bad polygon skipped");
                    continue;
                }
                out.greenAreas.push_back(std::move(area));
            }
        }

        // --- скамейки ---
        if (root.contains("benches") && root["benches"].is_array()) {
            for (const auto& item : root["benches"]) {
                CityBench bench;
                bench.x = OptionalNumber(item, "x", 0.0f);
                bench.z = OptionalNumber(item, "z", 0.0f);
                out.benches.push_back(bench);
            }
        }
    } catch (const nlohmann::json::exception& error) {
        LogWrite(LogLevel::Error,
                 std::format("City: unexpected JSON structure in {}: {}",
                             ToUtf8(path), error.what()));
        return false;
    }

    if (out.buildings.empty()) {
        LogWrite(LogLevel::Error, "City: no buildings in block data");
        return false;
    }

    LogWrite(LogLevel::Info, std::format(
        "City: loaded {} buildings, {} green areas, {} boulevards, "
        "{} paths, {} benches",
        out.buildings.size(), out.greenAreas.size(), out.boulevards.size(),
        out.paths.size(), out.benches.size()));
    return true;
}

} // namespace dsim
