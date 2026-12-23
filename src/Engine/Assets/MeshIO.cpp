#include "MeshIO.h"

#include <Engine/Core/Log.h>

#include <cstdio>
#include <cstring>
#include <format>

namespace dsim {
namespace {

// Заголовок .dsmesh — ровно 16 байт, см. формат в MeshIO.h.
struct MeshHeader
{
    char magic[4];     // 'D', 'S', 'M', '1'
    uint32_t version;
    uint32_t vertexCount;
    uint32_t indexCount;
};

constexpr uint32_t kCurrentVersion = 1;

} // namespace

bool MeshIO::Save(const std::wstring& filePath, const Mesh& mesh)
{
    // _wfopen — «широкий» fopen: путь как wchar_t (имена файлов Windows —
    // UTF-16; проект Windows-only, см. AGENTS.md).
    std::FILE* file = nullptr;
    const errno_t openResult = _wfopen_s(&file, filePath.c_str(), L"wb");
    if (openResult != 0 || file == nullptr) {
        LogWrite(LogLevel::Warn,
                 std::format("MeshIO::Save: cannot open '{}' for writing (errno {})",
                             ToUtf8(filePath), openResult));
        return false;
    }

    const MeshHeader header {
        { 'D', 'S', 'M', '1' },
        kCurrentVersion,
        static_cast<uint32_t>(mesh.GetVertices().size()),
        static_cast<uint32_t>(mesh.GetIndices().size()),
    };

    bool success = std::fwrite(&header, sizeof(header), 1, file) == 1;
    success = success &&
              std::fwrite(mesh.GetVertices().data(), sizeof(MeshVertex),
                          mesh.GetVertices().size(), file) == mesh.GetVertices().size();
    success = success &&
              std::fwrite(mesh.GetIndices().data(), sizeof(uint32_t),
                          mesh.GetIndices().size(), file) == mesh.GetIndices().size();

    std::fclose(file);

    if (!success) {
        LogWrite(LogLevel::Warn, "MeshIO::Save: write error");
        return false;
    }

    LogWrite(LogLevel::Info,
             std::format("MeshIO::Save: '{}' ({} vertices, {} indices)",
                         ToUtf8(filePath), header.vertexCount, header.indexCount));
    return true;
}

std::unique_ptr<Mesh> MeshIO::Load(const std::wstring& filePath)
{
    std::FILE* file = nullptr;
    const errno_t openResult = _wfopen_s(&file, filePath.c_str(), L"rb");
    if (openResult != 0 || file == nullptr) {
        LogWrite(LogLevel::Warn,
                 std::format("MeshIO::Load: cannot open '{}' (errno {})",
                             ToUtf8(filePath), openResult));
        return nullptr;
    }

    // Размер файла — для проверки адекватности счётчиков до чтения.
    std::fseek(file, 0, SEEK_END);
    const long fileSize = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);

    MeshHeader header {};
    const bool headerRead = std::fread(&header, sizeof(header), 1, file) == 1;
    if (!headerRead || std::memcmp(header.magic, "DSM1", 4) != 0) {
        LogWrite(LogLevel::Warn,
                 std::format("MeshIO::Load: '{}' is not a .dsmesh file (bad magic)",
                             ToUtf8(filePath)));
        std::fclose(file);
        return nullptr;
    }
    if (header.version != kCurrentVersion) {
        LogWrite(LogLevel::Warn,
                 std::format("MeshIO::Load: unsupported .dsmesh version {} (expected {})",
                             header.version, kCurrentVersion));
        std::fclose(file);
        return nullptr;
    }

    // Считаем, сколько байт должно быть в файле, и сверяемся с размером.
    // Без этой проверки испорченный/обрезанный файл заставил бы fread
    // прочитать мусор (или crash-условия в аллокаторах vector).
    const size_t expectedBytes = sizeof(MeshHeader) +
                                 static_cast<size_t>(header.vertexCount) * sizeof(MeshVertex) +
                                 static_cast<size_t>(header.indexCount) * sizeof(uint32_t);
    if (fileSize < 0 || static_cast<size_t>(fileSize) != expectedBytes) {
        LogWrite(LogLevel::Warn,
                 std::format("MeshIO::Load: '{}' truncated or corrupted "
                             "(file {} bytes, expected {})",
                             ToUtf8(filePath), fileSize, expectedBytes));
        std::fclose(file);
        return nullptr;
    }

    auto mesh = std::make_unique<Mesh>();
    auto& vertices = mesh->GetVertices();
    auto& indices = mesh->GetIndices();
    vertices.resize(header.vertexCount);
    indices.resize(header.indexCount);

    const bool verticesRead = std::fread(vertices.data(), sizeof(MeshVertex),
                                         header.vertexCount, file) == header.vertexCount;
    const bool indicesRead = std::fread(indices.data(), sizeof(uint32_t),
                                        header.indexCount, file) == header.indexCount;
    std::fclose(file);

    if (!verticesRead || !indicesRead) {
        LogWrite(LogLevel::Warn, "MeshIO::Load: read error");
        return nullptr;
    }

    LogWrite(LogLevel::Info,
             std::format("MeshIO::Load: '{}' ({} vertices, {} indices)",
                         ToUtf8(filePath), header.vertexCount, header.indexCount));
    return mesh;
}

} // namespace dsim