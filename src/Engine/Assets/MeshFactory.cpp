#include "MeshFactory.h"

#include <algorithm>
#include <cmath>

namespace dsim {
namespace {

// Одна грань куба: нормаль + 4 вершины по часовой... нет — против часовой,
// если смотреть на грань снаружи (см. соглашение в MeshFactory.h).
struct CubeFace
{
    DirectX::XMFLOAT3 normal;
    DirectX::XMFLOAT3 corners[4];
};

// «Развёртка» куба: каждая грань начинается с нижнего-левого угла,
// как его видит наблюдатель снаружи. Координаты уже в диапазоне -0.5..0.5,
// то есть сторона куба равна 1.
constexpr CubeFace kCubeFaces[6] = {
    // +Z (передняя грань, смотрит на нас при yaw=0 орбитальной камеры)
    { { 0.0f, 0.0f, 1.0f },
      { { -0.5f, -0.5f, 0.5f }, { 0.5f, -0.5f, 0.5f },
        { 0.5f, 0.5f, 0.5f },  { -0.5f, 0.5f, 0.5f } } },
    // -Z (задняя)
    { { 0.0f, 0.0f, -1.0f },
      { { 0.5f, -0.5f, -0.5f }, { -0.5f, -0.5f, -0.5f },
        { -0.5f, 0.5f, -0.5f }, { 0.5f, 0.5f, -0.5f } } },
    // +X (правая)
    { { 1.0f, 0.0f, 0.0f },
      { { 0.5f, -0.5f, 0.5f }, { 0.5f, -0.5f, -0.5f },
        { 0.5f, 0.5f, -0.5f }, { 0.5f, 0.5f, 0.5f } } },
    // -X (левая)
    { { -1.0f, 0.0f, 0.0f },
      { { -0.5f, -0.5f, -0.5f }, { -0.5f, -0.5f, 0.5f },
        { -0.5f, 0.5f, 0.5f },  { -0.5f, 0.5f, -0.5f } } },
    // +Y (верхняя)
    { { 0.0f, 1.0f, 0.0f },
      { { -0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f },
        { 0.5f, 0.5f, -0.5f }, { -0.5f, 0.5f, -0.5f } } },
    // -Y (нижняя)
    { { 0.0f, -1.0f, 0.0f },
      { { -0.5f, -0.5f, -0.5f }, { 0.5f, -0.5f, -0.5f },
        { 0.5f, -0.5f, 0.5f },  { -0.5f, -0.5f, 0.5f } } },
};

// --- Хелперы городских примитивов (M8) ---

// Знаковая площадь кольца в плоскости (x, z): в XMFLOAT2 поле .x — восток,
// .y — север. > 0 — обход против часовой на чертеже «x вправо, z вверх».
//
// Зачем нужно: для нормали крыши +Y и нормалей стен наружу кольцо должно
// обходиться «по часовой» на этом чертеже (площадь < 0). Вывод — из правила
// правой руки: у треугольника (p0, p1, p2) y-составляющая нормали
// (p1-p0)×(p2-p0) равна МИНУС знаковой площади треугольника в плоскости
// (x, z). Проверено на квадрате (0,0)->(0,1)->(1,1)->(1,0): площадь -2,
// веер от центроида даёт нормаль +Y, стены — наружу.
float SignedRingArea(const std::vector<DirectX::XMFLOAT2>& ring)
{
    float area = 0.0f;
    const size_t n = ring.size();
    for (size_t i = 0; i < n; ++i) {
        const DirectX::XMFLOAT2& a = ring[i];
        const DirectX::XMFLOAT2& b = ring[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
    }
    return area * 0.5f;
}

// Удаляет подряд идущие дубликаты точек; у колец (dropWrapDuplicate) —
// ещё и последнюю, если она совпадает с первой. Дубликаты дают нулевые
// рёбра: деление на нулевую длину в нормалях и NaN в вершинах.
std::vector<DirectX::XMFLOAT2> DedupRing(
    const std::vector<DirectX::XMFLOAT2>& ring, bool dropWrapDuplicate)
{
    std::vector<DirectX::XMFLOAT2> result;
    result.reserve(ring.size());
    for (const auto& point : ring) {
        if (result.empty() ||
            point.x != result.back().x || point.y != result.back().y) {
            result.push_back(point);
        }
    }
    if (dropWrapDuplicate && result.size() >= 2 &&
        result.front().x == result.back().x &&
        result.front().y == result.back().y) {
        result.pop_back();
    }
    return result;
}

// Добавить вершину в меш — общая операция всех городских примитивов.
void PushCityVertex(std::vector<MeshVertex>& vertices,
                    const DirectX::XMFLOAT3& position,
                    const DirectX::XMFLOAT3& normal,
                    const DirectX::XMFLOAT2& uv)
{
    MeshVertex vertex {};
    vertex.position = position;
    vertex.normal = normal;
    vertex.uv = uv;
    vertices.push_back(vertex);
}

// Векторное произведение (z-компонента) для треугольника (o, a, b) в плоскости
// (x, z): > 0 — поворот влево (против часовой), < 0 — вправо. Знак определяет,
// выпуклая ли вершина 'a' относительно направления обхода кольца.
float Cross2D(const DirectX::XMFLOAT2& o, const DirectX::XMFLOAT2& a,
              const DirectX::XMFLOAT2& b)
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

// Лежит ли точка p внутри треугольника (a, b, c)? Точка на границе считается
// лежащей внутри (консервативно: такой вершина не образует «ухо»).
bool PointInTriangle(const DirectX::XMFLOAT2& p,
                     const DirectX::XMFLOAT2& a,
                     const DirectX::XMFLOAT2& b,
                     const DirectX::XMFLOAT2& c)
{
    const float d1 = Cross2D(a, b, p);
    const float d2 = Cross2D(b, c, p);
    const float d3 = Cross2D(c, a, p);
    const bool hasNegative = d1 < 0.0f || d2 < 0.0f || d3 < 0.0f;
    const bool hasPositive = d1 > 0.0f || d2 > 0.0f || d3 > 0.0f;
    // Все три произведения одного знака (или среди них нули) — точка внутри.
    return !(hasNegative && hasPositive);
}

// Триангуляция простого полигона «отрезанием ушей» (ear clipping). Возвращает
// список индексов вершин: каждый треугольник — три последующих элемента,
// индексы относятся к входному кольцу. Порядок обхода сохраняется, поэтому
// нормаль получаемых треугольников совпадает с направлением веера в порядке
// кольца (у крышки при площади кольца < 0 это +Y).
//
// Зачем не веер от центроида (прежний вариант): у невыпуклых полигонов
// (дома с дворами, Г/П-образные — 54 из 114 в block.json) веерные треугольники
// выходят за контур: над крышей повисают «козырьки» — треугольники, которых в
// здании нет, и они бросают ложные тени.
//
// Метод: «ухо» — треугольник (prev, curr, next) выпуклой вершины, внутри
// которого нет ни одной другой вершины полигона. Отрезаем ухо (удаляем curr)
// и повторяем, пока не останется три вершины. Худший случай O(n^3), но
// контуры малы (до 25 вершин в данных) — быстрее веера не станет заметно.
//
// Требования: кольцо простое (без самопересечений — проверено на данных
// block.json) и невырожденное. Если ухо не найдено (такого кольца быть не
// должно), возвращает пустой вектор — вызывающий сторона решает, чем заменить.
std::vector<uint32_t> TriangulateRing(
    const std::vector<DirectX::XMFLOAT2>& ring)
{
    std::vector<uint32_t> triangles;
    const size_t n = ring.size();
    if (n < 3) {
        return triangles;
    }

    // Знак выпуклости: при площади кольца < 0 (обход «по часовой» на чертеже
    // x-вправо/z-вверх) выпуклая вершина даёт правый поворот (cross < 0),
    // при площади > 0 — левый. Умножение на areaSign сводит оба случая.
    const float areaSign = SignedRingArea(ring) < 0.0f ? -1.0f : 1.0f;

    // Рабочий список индексов вершин кольца; уши отрезаем удалением из него.
    std::vector<uint32_t> polygon;
    polygon.reserve(n);
    for (uint32_t i = 0; i < n; ++i) {
        polygon.push_back(i);
    }

    while (polygon.size() > 3) {
        bool earFound = false;
        const size_t m = polygon.size();
        for (size_t i = 0; i < m && !earFound; ++i) {
            const size_t prevIndex = (i + m - 1) % m;
            const size_t nextIndex = (i + 1) % m;
            const DirectX::XMFLOAT2& prev = ring[polygon[prevIndex]];
            const DirectX::XMFLOAT2& curr = ring[polygon[i]];
            const DirectX::XMFLOAT2& next = ring[polygon[nextIndex]];

            // Выпуклая вершина (знак с учётом обхода кольца) — кандидат в ухо.
            if (Cross2D(prev, curr, next) * areaSign <= 0.0f) {
                continue;
            }
            // Ухо: внутри треугольника кандидата нет других вершин полигона.
            bool containsVertex = false;
            for (size_t j = 0; j < m; ++j) {
                if (j == prevIndex || j == i || j == nextIndex) {
                    continue;
                }
                if (PointInTriangle(ring[polygon[j]], prev, curr, next)) {
                    containsVertex = true;
                    break;
                }
            }
            if (containsVertex) {
                continue;
            }

            // Отрезаем ухо: треугольник в порядке кольца, вершину curr — нет.
            triangles.push_back(polygon[prevIndex]);
            triangles.push_back(polygon[i]);
            triangles.push_back(polygon[nextIndex]);
            polygon.erase(polygon.begin() + static_cast<std::ptrdiff_t>(i));
            earFound = true;
        }
        if (!earFound) {
            // Ушей нет: самопересечения или вырожденное кольцо — триангулировать
            // нечего (на валидных данных не случается).
            return {};
        }
    }

    // Последние три вершины — финальный треугольник.
    triangles.push_back(polygon[0]);
    triangles.push_back(polygon[1]);
    triangles.push_back(polygon[2]);
    return triangles;
}

} // namespace

std::unique_ptr<Mesh> MeshFactory::CreateCube()
{
    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    // UV каждой вершины квада: (0,0) нижний-левый .. (1,1) верхний-правый.
    // Для M2 UV не используются (нет текстур), но заполняем сразу —
    // формат .dsmesh и шейдер их ожидают.
    constexpr DirectX::XMFLOAT2 kFaceUV[4] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f },
    };

    for (const CubeFace& face : kCubeFaces) {
        const uint32_t baseIndex = static_cast<uint32_t>(vertices.size());

        for (uint32_t corner = 0; corner < 4; ++corner) {
            MeshVertex vertex {};
            vertex.position = face.corners[corner];
            vertex.normal = face.normal; // у грани одна нормаль на все вершины
            vertex.uv = kFaceUV[corner];
            vertices.push_back(vertex);
        }

        // Квад из двух треугольников «веером» от вершины 0: (0,1,2) и (0,2,3).
        // Порядок обхода — против часовой снаружи (см. соглашение выше).
        indices.push_back(baseIndex + 0);
        indices.push_back(baseIndex + 1);
        indices.push_back(baseIndex + 2);
        indices.push_back(baseIndex + 0);
        indices.push_back(baseIndex + 2);
        indices.push_back(baseIndex + 3);
    }

    return mesh; // GPU-буферы создаст вызывающий код через Mesh::Upload
}

std::unique_ptr<Mesh> MeshFactory::CreatePlane()
{
    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    // Квад в плоскости XZ (y = 0). Порядок вершин выбран так, чтобы
    // нормаль по правилу правой руки (v1-v0)×(v2-v0) была +Y:
    //   e1 = (0,0,1), e2 = (1,0,1) -> e1×e2 = (0,1,0). Проверено.
    constexpr DirectX::XMFLOAT3 kPositions[4] = {
        { -0.5f, 0.0f, -0.5f },
        { -0.5f, 0.0f,  0.5f },
        {  0.5f, 0.0f,  0.5f },
        {  0.5f, 0.0f, -0.5f },
    };
    constexpr DirectX::XMFLOAT2 kUV[4] = {
        { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f },
    };

    const DirectX::XMFLOAT3 kNormal { 0.0f, 1.0f, 0.0f };
    for (uint32_t i = 0; i < 4; ++i) {
        MeshVertex vertex {};
        vertex.position = kPositions[i];
        vertex.normal = kNormal;
        vertex.uv = kUV[i];
        vertices.push_back(vertex);
    }

    indices.insert(indices.end(), { 0, 1, 2, 0, 2, 3 });
    return mesh;
}

std::unique_ptr<Mesh> MeshFactory::CreateSphere(uint32_t sectorCount,
                                                uint32_t stackCount)
{
    // Защита от вырожденных параметров (0 делений — не меш).
    // Скобки вокруг std::max: windows.h определяет макросы min/max,
    // который иначе «съел» бы имя std::max( -> C2589.
    sectorCount = (std::max)(sectorCount, 3u);
    stackCount = (std::max)(stackCount, 2u);

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    constexpr float kRadius = 0.5f;
    constexpr float kPi = 3.14159265f;

    // «Сетка» на поверхности сферы: (stackCount+1) строк × (sectorCount+1)
    // столбцов. phi идёт от 0 (северный полюс, +Y) до π (южный),
    // theta — вокруг оси Y. Последняя строка/столбец дублируют первые —
    // это шов для UV (у шва разные текстурные координаты, вершины не сливаем).
    for (uint32_t stack = 0; stack <= stackCount; ++stack) {
        const float phi = kPi * static_cast<float>(stack) /
                          static_cast<float>(stackCount);
        for (uint32_t sector = 0; sector <= sectorCount; ++sector) {
            const float theta = 2.0f * kPi * static_cast<float>(sector) /
                                static_cast<float>(sectorCount);

            MeshVertex vertex {};
            // Левосторонняя ориентация: theta=0 -> +Z, рост theta -> к +X.
            vertex.position = DirectX::XMFLOAT3 {
                kRadius * std::sin(phi) * std::sin(theta),
                kRadius * std::cos(phi),
                kRadius * std::sin(phi) * std::cos(theta),
            };
            // Нормаль сферы = нормализованный радиус-вектор (центр в нуле),
            // поэтому просто позиция, делённая на радиус.
            vertex.normal = DirectX::XMFLOAT3 {
                std::sin(phi) * std::sin(theta),
                std::cos(phi),
                std::sin(phi) * std::cos(theta),
            };
            vertex.uv = DirectX::XMFLOAT2 {
                static_cast<float>(sector) / static_cast<float>(sectorCount),
                1.0f - static_cast<float>(stack) / static_cast<float>(stackCount),
            };
            vertices.push_back(vertex);
        }
    }

    // Квады между соседними узлами сетки — по два треугольника.
    // Порядок (v00, v10, v11) + (v00, v11, v01) — против часовой снаружи:
    // проверка правилом правой руки на экваторе (phi=π/2, theta≈0) даёт
    // нормаль ~+Z, т.е. наружу. У полюсов треугольники вырождаются
    // (две вершины совпадают) — растеризатор их молча отбрасывает.
    const uint32_t rowSize = sectorCount + 1;
    for (uint32_t stack = 0; stack < stackCount; ++stack) {
        for (uint32_t sector = 0; sector < sectorCount; ++sector) {
            const uint32_t v00 = stack * rowSize + sector;
            const uint32_t v01 = v00 + 1;          // следующий столбец, та же строка
            const uint32_t v10 = v00 + rowSize;    // следующая строка
            const uint32_t v11 = v10 + 1;

            indices.push_back(v00);
            indices.push_back(v10);
            indices.push_back(v11);
            indices.push_back(v00);
            indices.push_back(v11);
            indices.push_back(v01);
        }
    }

    return mesh;
}

std::unique_ptr<Mesh> MeshFactory::CreatePrism(
    const std::vector<DirectX::XMFLOAT2>& ring, float height)
{
    if (ring.size() < 3 || !(height > 0.0f)) {
        return nullptr;
    }

    // Порядок кольца: убираем дубликаты, разворачиваем при положительной
    // площади (см. SignedRingArea). Тогда крыша получит нормаль +Y,
    // стены — наружу.
    std::vector<DirectX::XMFLOAT2> oriented = DedupRing(ring, true);
    if (oriented.size() < 3) {
        return nullptr;
    }
    if (SignedRingArea(oriented) > 0.0f) {
        std::reverse(oriented.begin(), oriented.end());
    }
    if (SignedRingArea(oriented) == 0.0f) {
        return nullptr; // вырожденное кольцо: все точки на одной линии
    }

    const size_t n = oriented.size();

    // Триангуляция контура крыши и основания «отрезанием ушей» (см.
    // TriangulateRing): корректна и для невыпуклых колец. Пустой вектор —
    // вырожденное/самопересекающееся кольцо; тогда падаем на веер от центроида.
    const std::vector<uint32_t> capTriangles = TriangulateRing(oriented);

    // Центроид кольца нужен только для запасного веера от центроида
    // (вырожденные/самопересекающиеся контуры; см. TriangulateRing).
    const DirectX::XMFLOAT2 centroid = [&oriented, n]() {
        float cx = 0.0f;
        float cz = 0.0f;
        for (const auto& point : oriented) {
            cx += point.x;
            cz += point.y;
        }
        return DirectX::XMFLOAT2 { cx / static_cast<float>(n),
                                   cz / static_cast<float>(n) };
    }();

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    // 8 метров на повтор текстуры — единый масштаб городских поверхностей
    // (земля, парки, бульвар, здания):checker-клетка одного физического
    // размера везде, независимо от габаритов объекта.
    constexpr float kUvScale = 0.125f;
    const DirectX::XMFLOAT3 upNormal { 0.0f, 1.0f, 0.0f };
    const DirectX::XMFLOAT3 downNormal { 0.0f, -1.0f, 0.0f };

    // --- Стены: по 4 вершины на ребро (у каждого ребра своя нормаль и UV) ---
    float alongU = 0.0f; // накопленная длина рёбер вдоль периметра, метры
    for (size_t i = 0; i < n; ++i) {
        const DirectX::XMFLOAT2& a = oriented[i];
        const DirectX::XMFLOAT2& b = oriented[(i + 1) % n];
        const float dx = b.x - a.x;
        const float dz = b.y - a.y;
        const float edgeLength = std::sqrt(dx * dx + dz * dz);

        // Наружная нормаль: cross(ребро, up) = (-dz, 0, dx) / |ребро|.
        // Для кольца с площадью < 0 это направление наружу (проверено
        // на квадрате (0,0)->(0,1)->(1,1)->(1,0): ребро x=0 даёт -X).
        const DirectX::XMFLOAT3 normal { -dz / edgeLength, 0.0f,
                                         dx / edgeLength };

        const uint32_t base = static_cast<uint32_t>(vertices.size());
        const float u0 = alongU * kUvScale;
        const float u1 = (alongU + edgeLength) * kUvScale;
        const float vTop = height * kUvScale;
        // Квад (a0, b0, b1, a1): низ от a к b, верх обратно. Треугольники
        // (a0,b0,b1) и (a0,b1,a1) — нормаль наружу (правило правой руки).
        PushCityVertex(vertices, { a.x, 0.0f, a.y }, normal, { u0, 0.0f });
        PushCityVertex(vertices, { b.x, 0.0f, b.y }, normal, { u1, 0.0f });
        PushCityVertex(vertices, { b.x, height, b.y }, normal, { u1, vTop });
        PushCityVertex(vertices, { a.x, height, a.y }, normal, { u0, vTop });
        indices.insert(indices.end(), { base, base + 1, base + 2,
                                        base, base + 2, base + 3 });
        alongU += edgeLength;
    }

    // --- Крыша: триангулированный контур, нормаль +Y ---
    // Вершины кольца добавляются один раз — их используют и треугольники
    // «ушей», и запасной веер.
    const uint32_t roofBase = static_cast<uint32_t>(vertices.size());
    for (const auto& point : oriented) {
        PushCityVertex(vertices, { point.x, height, point.y }, upNormal,
                       { point.x * kUvScale, point.y * kUvScale });
    }
    if (!capTriangles.empty()) {
        // Порядок кольца сохранён → нормаль +Y (то же соглашение, что у веера).
        for (const uint32_t index : capTriangles) {
            indices.push_back(roofBase + index);
        }
    } else {
        // Запасной веер от центроида для вырожденных/самопересекающихся колец
        // (на валидных данных не случается). У невыпуклого контура веер вышел
        // бы за здание — известный артефакт, но меш остаётся валидным.
        const uint32_t roofCenter = static_cast<uint32_t>(vertices.size());
        PushCityVertex(vertices, { centroid.x, height, centroid.y }, upNormal,
                       { centroid.x * kUvScale, centroid.y * kUvScale });
        for (size_t i = 0; i < n; ++i) {
            const size_t next = (i + 1) % n;
            indices.push_back(roofCenter);
            indices.push_back(roofBase + static_cast<uint32_t>(i));
            indices.push_back(roofBase + static_cast<uint32_t>(next));
        }
    }

    // --- Основание: та же триангуляция в обратном порядке, нормаль -Y ---
    const uint32_t floorBase = static_cast<uint32_t>(vertices.size());
    for (const auto& point : oriented) {
        PushCityVertex(vertices, { point.x, 0.0f, point.y }, downNormal,
                       { point.x * kUvScale, point.y * kUvScale });
    }
    if (!capTriangles.empty()) {
        for (size_t t = 0; t < capTriangles.size(); t += 3) {
            indices.push_back(floorBase + capTriangles[t]);
            indices.push_back(floorBase + capTriangles[t + 2]);
            indices.push_back(floorBase + capTriangles[t + 1]);
        }
    } else {
        const uint32_t floorCenter = static_cast<uint32_t>(vertices.size());
        PushCityVertex(vertices, { centroid.x, 0.0f, centroid.y }, downNormal,
                       { centroid.x * kUvScale, centroid.y * kUvScale });
        for (size_t i = 0; i < n; ++i) {
            const size_t next = (i + 1) % n;
            indices.push_back(floorCenter);
            indices.push_back(floorBase + static_cast<uint32_t>(next));
            indices.push_back(floorBase + static_cast<uint32_t>(i));
        }
    }

    return mesh;
}

std::unique_ptr<Mesh> MeshFactory::CreateRibbon(
    const std::vector<DirectX::XMFLOAT2>& points, float width, float y)
{
    if (points.size() < 2 || !(width > 0.0f)) {
        return nullptr;
    }

    // Убираем подряд идущие дубликаты: вырожденный сегмент дал бы NaN
    // в касательной.
    std::vector<DirectX::XMFLOAT2> path;
    path.reserve(points.size());
    for (const auto& point : points) {
        if (path.empty() || point.x != path.back().x ||
            point.y != path.back().y) {
            path.push_back(point);
        }
    }
    if (path.size() < 2) {
        return nullptr;
    }

    const size_t n = path.size();

    // Нормали к отрезкам единичные: длинный участок не перетягивает
    // биссектрису на себя при повороте бульвара на 90 градусов.
    const auto side = [&path](size_t i) {
        const float dx = path[i + 1].x - path[i].x;
        const float dz = path[i + 1].y - path[i].y;
        const float len = std::hypot(dx, dz);
        return DirectX::XMFLOAT2{ -dz / len, dx / len };
    };

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    constexpr float kUvScale = 0.125f; // 8 метров на повтор вдоль длины
    const DirectX::XMFLOAT3 normal { 0.0f, 1.0f, 0.0f };
    const float halfWidth = width * 0.5f;

    // Два ряда вершин: левый (путь + perp*width/2) и правый (путь - ...),
    // где perp = (-t.y, t.x) — касательная, повёрнутая на 90°.
    float alongU = 0.0f;
    uint32_t previousLeft = 0;
    uint32_t previousRight = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i > 0) {
            const float dx = path[i].x - path[i - 1].x;
            const float dz = path[i].y - path[i - 1].y;
            alongU += std::sqrt(dx * dx + dz * dz);
        }
        const auto a = side(i == 0 ? 0 : i - 1);
        const auto b = side(i + 1 < n ? i : n - 2);
        // Проекция смещения на обе нормали должна быть равна полуширине.
        // На разворотах острее 120° ограничиваем длину стыка двумя полуширинами.
        const float divisor = 1.0f + a.x * b.x + a.y * b.y;
        const DirectX::XMFLOAT2 perpendicular = divisor < 0.5f ? a :
            DirectX::XMFLOAT2{ (a.x + b.x) / divisor, (a.y + b.y) / divisor };
        const DirectX::XMFLOAT2 left {
            path[i].x + perpendicular.x * halfWidth,
            path[i].y + perpendicular.y * halfWidth };
        const DirectX::XMFLOAT2 right {
            path[i].x - perpendicular.x * halfWidth,
            path[i].y - perpendicular.y * halfWidth };

        const uint32_t base = static_cast<uint32_t>(vertices.size());
        const float u = alongU * kUvScale;
        PushCityVertex(vertices, { left.x, y, left.y }, normal, { u, 0.0f });
        PushCityVertex(vertices, { right.x, y, right.y }, normal, { u, 1.0f });

        if (i > 0) {
            // Квад между рядами. Треугольники (l0, r1, r0) и (l0, l1, r1)
            // дают нормаль +Y: проверено на ленте вдоль +x — знаковая
            // площадь обоих треугольников в плоскости (x, z) отрицательна.
            indices.push_back(previousLeft);
            indices.push_back(base + 1);
            indices.push_back(previousRight);
            indices.push_back(previousLeft);
            indices.push_back(base);
            indices.push_back(base + 1);
        }
        previousLeft = base;
        previousRight = base + 1;
    }

    return mesh;
}

std::vector<DirectX::XMFLOAT2> MeshFactory::RoundCorners(const std::vector<DirectX::XMFLOAT2>& points,
                                                       float radius)
{
    if (points.size() < 3) return points;
    std::vector<DirectX::XMFLOAT2> result {points.front()};
    for (size_t i = 1; i + 1 < points.size(); ++i) {
        const auto a = points[i - 1], p = points[i], b = points[i + 1];
        const float incoming = std::atan2(p.y - a.y, p.x - a.x);
        const float outgoing = std::atan2(b.y - p.y, b.x - p.x);
        const float angle = std::remainder(outgoing - incoming, DirectX::XM_2PI);
        const float trim = radius * std::tan(std::abs(angle) / 2);
        // Мелкие отклонения OSM оставляем, соседние дуги не должны пересекаться.
        if (std::abs(angle) < 0.3f || trim > 0.49f * std::hypot(p.x - a.x, p.y - a.y) ||
            trim > 0.49f * std::hypot(b.x - p.x, b.y - p.y)) {
            result.push_back(p);
            continue;
        }
        const float r = std::copysign(radius, angle);
        const float cx = p.x - trim * std::cos(incoming) - r * std::sin(incoming);
        const float cz = p.y - trim * std::sin(incoming) + r * std::cos(incoming);
        // Шаг до 3°: отклонение хорды от внешней дуги меньше сантиметра.
        const int steps = static_cast<int>(std::ceil(std::abs(angle) / (DirectX::XM_PI / 60)));
        for (int j = 0; j <= steps; ++j) {
            const float t = incoming + angle * (static_cast<float>(j) / static_cast<float>(steps));
            result.push_back({cx + r * std::sin(t), cz - r * std::cos(t)});
        }
    }
    result.push_back(points.back());
    return result;
}

std::unique_ptr<Mesh> MeshFactory::CreateBoulevard(const std::vector<DirectX::XMFLOAT2>& route, float y,
                                                  std::span<const RoadAccess> accesses)
{
    using namespace DirectX;
    // Используем готовые поперечники ленты: сохраняются стыки, длина и UV.
    constexpr float kWidth = 14;
    auto ribbon = CreateRibbon(route, kWidth, y);
    if (!ribbon) return nullptr;
    // Расстояние от оси и превышение над асфальтом. Фаска 2 см,
    // за камнем — пологий спуск к окружающему грунту.
    const XMFLOAT2 profile[] = {{-7, -y}, {-6.6f, -0.035f}, {-6.5f, -0.03f}, {-4.1f, 0.08f}, {-3.92f, 0.08f},
        {-3.90f, 0.06f}, {-3.90f, 0}, {3.90f, 0}, {3.90f, 0.06f},
        {3.92f, 0.08f}, {4.1f, 0.08f}, {6.5f, -0.03f}, {6.6f, -0.035f}, {7, -y}};
    // У длинного прямого отрезка OSM могут быть только две вершины.
    // Вставляем сечения в начале и конце каждого скоса и плоской части.
    std::vector<float> cuts;
    for (const auto& access : accesses) {
        cuts.insert(cuts.end(), {access.begin - RoadAccess::kRamp, access.begin,
                                  access.end, access.end + RoadAccess::kRamp});
    }
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    struct Section { float station; XMFLOAT3 left, right; };
    std::vector<Section> sections;
    const auto& edges = ribbon->GetVertices();
    for (size_t i = 0; i < edges.size(); i += 2) {
        const Section next {edges[i].uv.x * 8, edges[i].position, edges[i + 1].position};
        if (i > 0) {
            const auto prev = sections.back();
            for (float cut : cuts) {
                if (cut <= prev.station + 0.001f || cut >= next.station - 0.001f) continue;
                const float t = (cut - prev.station) / (next.station - prev.station);
                auto blend = [t, y](XMFLOAT3 a, XMFLOAT3 b) {
                    return XMFLOAT3{std::lerp(a.x, b.x, t), y, std::lerp(a.z, b.z, t)};
                };
                sections.push_back({cut, blend(prev.left, next.left), blend(prev.right, next.right)});
            }
        }
        sections.push_back(next);
    }

    auto shape = [&](XMFLOAT2 point, float station) {
        for (const auto& access : accesses) {
            if (access.right != (point.x > 0)) continue;
            const float distance = (std::max)(access.begin - station, station - access.end);
            if (distance >= RoadAccess::kRamp) continue;
            const float t = 1 - (std::max)(0.f, distance) / RoadAccess::kRamp;
            const float offset = std::abs(point.x);
            // Оставляем 1 см камня: вертикальные грани не вырождаются в линии.
            if (offset <= 4.1f) point.y *= 1 - 0.875f * t;
            if (access.driveway) {
                // В проёме камень не должен выступать над раструбом.
                // Под ним сохраняем непрерывную поверхность бульвара.
                if (offset >= 3.9f && offset <= 4.1f && point.y > 0)
                    point.y = std::lerp(point.y, 0.001f, t);
                if (offset > 4.1f && offset <= 6.6f) {
                    const float target = 0.001f - 0.022f * (offset - 4.1f) / 3.f;
                    point.y = std::lerp(point.y, target, t);
                }
            }
            if (access.parking && offset >= 6.5f) {
                // Глубина места 5,4 м, за ним полоса для прохода 1,6 м.
                const float target = offset == 6.5f ? 9.5f : (offset == 6.6f ? 11.1f : 11.5f);
                point.x = std::copysign(std::lerp(offset, target, t), point.x);
                if (offset < 7) point.y = std::lerp(point.y, 0.f, t);
            }
        }
        return point;
    };
    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();
    for (size_t strip = 1; strip < std::size(profile); ++strip) {
        const auto a = profile[strip - 1], b = profile[strip];
        for (size_t i = 1; i < sections.size(); ++i) {
            const float mid = (sections[i - 1].station + sections[i].station) / 2;
            const RoadAccess* opening = nullptr;
            for (const auto& access : accesses) {
                if (access.right == (a.x > 0) && mid >= access.begin && mid <= access.end &&
                    (std::min)(std::abs(a.x), std::abs(b.x)) >= 4.1f) opening = &access;
            }
            const auto base = static_cast<uint32_t>(vertices.size());
            for (size_t row : {i - 1, i}) {
                const auto& section = sections[row];
                const auto left = XMLoadFloat3(&section.left);
                const auto across = XMVectorSubtract(XMLoadFloat3(&section.right), left);
                for (auto point : {a, b}) {
                    point = shape(point, section.station);
                    XMFLOAT3 pos;
                    XMStoreFloat3(&pos, XMVectorAdd(left, XMVectorScale(across, 0.5f + point.x / kWidth)));
                    pos.y += point.y;
                    XMFLOAT2 uv {section.station / 8, 0.5f + point.x / kWidth};
                    // Отдельные диапазоны V: карман (2..3) и проход (4..5).
                    if (opening) {
                        const bool bay = opening->parking && (std::max)(std::abs(a.x), std::abs(b.x)) <= 6.5f;
                        uv = {(section.station - opening->begin) / 8,
                              (bay ? 2.f : 4.f) + std::abs(point.x) / kWidth};
                    }
                    PushCityVertex(vertices, pos, {}, uv);
                }
            }
            // Диагонали учитывают также продольный уклон у въезда.
            const auto diagonal = [&](uint32_t j, uint32_t k) {
                return XMVectorSubtract(XMLoadFloat3(&vertices[base + j].position),
                                        XMLoadFloat3(&vertices[base + k].position));
            };
            const auto n = XMVector3Normalize(XMVector3Cross(diagonal(3, 0), diagonal(1, 2)));
            for (uint32_t j = 0; j < 4; ++j) XMStoreFloat3(&vertices[base + j].normal, n);
            indices.insert(indices.end(), {base, base + 3, base + 1, base, base + 2, base + 3});
        }
    }
    return mesh;
}

std::unique_ptr<Mesh> MeshFactory::CreateFlatPolygon(
    const std::vector<DirectX::XMFLOAT2>& ring, float y)
{
    if (ring.size() < 3) {
        return nullptr;
    }
    std::vector<DirectX::XMFLOAT2> oriented = DedupRing(ring, true);
    if (oriented.size() < 3) {
        return nullptr;
    }
    if (SignedRingArea(oriented) > 0.0f) {
        std::reverse(oriented.begin(), oriented.end());
    }
    if (SignedRingArea(oriented) == 0.0f) {
        return nullptr;
    }

    // Та же триангуляция «отрезанием ушей», что и у крыши в CreatePrism:
    // полигон парка/эстрады может быть невыпуклым, веер от центроида
    // вышел бы за контур.
    const size_t n = oriented.size();
    const std::vector<uint32_t> capTriangles = TriangulateRing(oriented);

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();

    constexpr float kUvScale = 0.125f; // 8 метров на повтор текстуры
    const DirectX::XMFLOAT3 normal { 0.0f, 1.0f, 0.0f };

    const uint32_t base = static_cast<uint32_t>(vertices.size());
    for (const auto& point : oriented) {
        PushCityVertex(vertices, { point.x, y, point.y }, normal,
                       { point.x * kUvScale, point.y * kUvScale });
    }
    if (!capTriangles.empty()) {
        // Порядок кольца сохранён → нормаль +Y.
        for (const uint32_t index : capTriangles) {
            indices.push_back(base + index);
        }
        return mesh;
    }

    // Запасной веер от центроида (вырожденное/самопересекающееся кольцо).
    float centerX = 0.0f;
    float centerZ = 0.0f;
    for (const auto& point : oriented) {
        centerX += point.x;
        centerZ += point.y;
    }
    centerX /= static_cast<float>(n);
    centerZ /= static_cast<float>(n);
    const uint32_t centerIndex = static_cast<uint32_t>(vertices.size());
    PushCityVertex(vertices, { centerX, y, centerZ }, normal,
                   { centerX * kUvScale, centerZ * kUvScale });
    for (size_t i = 0; i < n; ++i) {
        const size_t next = (i + 1) % n;
        indices.push_back(centerIndex);
        indices.push_back(base + static_cast<uint32_t>(i));
        indices.push_back(base + static_cast<uint32_t>(next));
    }

    return mesh;
}

} // namespace dsim
