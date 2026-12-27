#pragma once

#include <Engine/Assets/Mesh.h>

namespace game {
// Основная крона сохраняет силуэт, дополнительная листва видна вблизи.
void BuildPoplar(dsim::Mesh& wood, dsim::Mesh& crown, dsim::Mesh& detail);
}
