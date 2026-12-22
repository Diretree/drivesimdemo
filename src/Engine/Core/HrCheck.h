#pragma once

// Макросы проверки HRESULT.
//
// COM-вызовы DirectX возвращают HRESULT — код успеха или ошибки.
// Игнорировать их нельзя: проигнорированная ошибка создания устройства или
// буфера приведёт к необъяснимым падениям позже. На этапах инициализации и
// загрузки ресурсов ошибки правильно обрабатывать исключениями (см. AGENTS.md),
// поэтому здесь — бросание std::runtime_error с кодом и местом ошибки.

#include <windows.h>

#include <format>
#include <stdexcept>

namespace dsim {

// Возвращает hr, если это код успеха; иначе бросает исключение с подробностями.
// Без [[nodiscard]]: макрос DSIM_REQUIRE обычно используется как инструкция.
inline HRESULT Require(HRESULT hr, const char* expression, const char* file, int line)
{
    if (FAILED(hr)) {
        throw std::runtime_error(std::format(
            "COM call failed: {} -> HRESULT 0x{:08X} ({}:{})",
            expression,
            static_cast<unsigned int>(hr),
            file,
            line));
    }
    return hr;
}

} // namespace dsim

// Использование: DSIM_REQUIRE(pDevice->CreateBuffer(&desc, nullptr, &pBuffer));
#define DSIM_REQUIRE(hr) ::dsim::Require((hr), #hr, __FILE__, __LINE__)