#pragma once

// Минимальная умная обёртка над COM-интерфейсами (RAII).
//
// COM-объекты живут по счётчику ссылок: AddRef() увеличивает, Release()
// уменьшает; при достижении нуля объект уничтожается. Забыть Release() —
// значит утечь памятью. ComPtr автоматически вызывает Release() в деструкторе —
// тот же принцип, что у std::unique_ptr, но со счётчиком ссылок.
//
// Нюанс COM: функции создания (D3D11CreateDevice, CreateBuffer, QueryInterface)
// возвращают указатель УЖЕ с одной захваченной ссылкой «для нас». Такой
// указатель нужно забирать через Attach() (без AddRef), иначе счётчик
// задвоится и объект утечёт.
//
// Использование:
//   ID3D11Device* raw = nullptr;
//   DSIM_REQUIRE(D3D11CreateDevice(..., &raw, ...));
//   ComPtr<ID3D11Device> device;
//   device.Attach(raw);            // владение без AddRef
//   device->GetImmediateContext(); // работает через operator->

#include <utility>

namespace dsim {

template <typename T>
class ComPtr
{
public:
    ComPtr() noexcept = default;
    ComPtr(std::nullptr_t) noexcept {}

    // Принимает «лишнюю» ссылку (например, при копировании владения).
    explicit ComPtr(T* p) noexcept : ptr_(p)
    {
        if (ptr_ != nullptr) {
            ptr_->AddRef();
        }
    }

    ComPtr(const ComPtr& other) noexcept : ptr_(other.ptr_)
    {
        if (ptr_ != nullptr) {
            ptr_->AddRef();
        }
    }

    ComPtr& operator=(const ComPtr& other) noexcept
    {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            if (ptr_ != nullptr) {
                ptr_->AddRef();
            }
        }
        return *this;
    }

    // Перемещение: указатель «украдается», источник становится пустым.
    ComPtr(ComPtr&& other) noexcept : ptr_(std::exchange(other.ptr_, nullptr)) {}

    ComPtr& operator=(ComPtr&& other) noexcept
    {
        if (this != &other) {
            Reset();
            ptr_ = std::exchange(other.ptr_, nullptr);
        }
        return *this;
    }

    ~ComPtr() { Reset(); }

    // Освобождает текущий объект и опустошает обёртку.
    void Reset() noexcept
    {
        if (ptr_ != nullptr) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

    // Забирает владение «сырым» указателем БЕЗ AddRef.
    // Для указателей, возвращённых функциями создания COM-объектов.
    void Attach(T* p) noexcept
    {
        Reset();
        ptr_ = p;
    }

    T* Get() const noexcept { return ptr_; }
    T* operator->() const noexcept { return ptr_; }
    T& operator*() const noexcept { return *ptr_; }
    explicit operator bool() const noexcept { return ptr_ != nullptr; }

private:
    T* ptr_ = nullptr;
};

} // namespace dsim