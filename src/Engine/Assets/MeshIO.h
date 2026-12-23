#pragma once

// Загрузка/сохранение мешей в собственном бинарном формате .dsmesh.
//
// Формат (docs/ARCHITECTURE.md, раздел 5), все числа little-endian:
//   Offset  Size  Поле
//   0       4     magic: 'DSM1'
//   4       4     version: uint32 (текущий = 1)
//   8       4     vertexCount: uint32
//   12      4     indexCount: uint32
//   16      ...   vertices: [pos(3×f32), normal(3×f32), uv(2×f32)] × vertexCount
//   ...     ...   indices: uint32 × indexCount
//
// В реальном проекте .dsmesh готовил бы экспортёр из Blender. Здесь мы
// сохраняем на диск меши, сгенерированные MeshFactory, и читаем обратно —
// это демонстрирует весь конвейер ассета: генерация -> сериализация ->
// десериализация -> загрузка на GPU.
//
// Little-endian: x86/x64 — little-endian, поэтому заголовок и данные пишутся
// «как есть». При переходе на big-endian платформы понадобился бы swap.

#include <Engine/Assets/Mesh.h>

#include <memory>
#include <string>

namespace dsim {

class MeshIO
{
public:
    // Сохраняет меш в файл. Возвращает false при ошибке ввода-вывода (пишет в лог).
    static bool Save(const std::wstring& filePath, const Mesh& mesh);

    // Загружает меш из .dsmesh. Возвращает nullptr при ошибке (пишет в лог).
    // GPU-буферы НЕ создаются — вызывающий код сам вызывает mesh->Upload(device).
    static std::unique_ptr<Mesh> Load(const std::wstring& filePath);
};

} // namespace dsim