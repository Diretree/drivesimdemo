#include "Window.h"

#include "Log.h"

#include <windowsx.h> // GET_X_LPARAM / GET_Y_LPARAM (координаты из lParam)

namespace dsim {
namespace {

// Имя класса окна. Регистрация класса — обязательный шаг Win32: система хранит
// «рецепт» окна (обработчик сообщений, курсор, иконка) под именем класса,
// а окно создаётся уже по этому имени.
constexpr wchar_t kWindowClassName[] = L"dsim.WindowClass";

} // namespace

bool Window::Init(const WindowConfig& config)
{
    width_ = config.width;
    height_ = config.height;

    // --- 1. Регистрация класса окна ---
    WNDCLASSEXW windowClass {};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpszClassName = kWindowClassName;        // имя класса (обязательное поле!)
    windowClass.style = CS_HREDRAW | CS_VREDRAW;       // перерисовывать при смене размера
    windowClass.lpfnWndProc = &Window::WndProcThunk;   // наш статический обработчик
    windowClass.hInstance = GetModuleHandle(nullptr);  // текущий исполняемый файл
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);

    if (RegisterClassExW(&windowClass) == 0) {
        // GetLastError() — обязательный спутник любого Win32-вызова:
        // без него мы не узнаем ПРИЧИНУ отказа.
        LogWrite(LogLevel::Error,
                 "Failed to register window class (Win32 error " + std::to_string(GetLastError()) + ")");
        return false;
    }

    // --- 2. Создание окна ---
    // lpParam = this: указатель на объект «проскочит» через WM_NCCREATE,
    // и WndProcThunk сохранит его в пользовательских данных окна.
    hwnd_ = CreateWindowExW(
        /*dwExStyle=*/0,
        kWindowClassName,
        config.title.c_str(),
        WS_OVERLAPPEDWINDOW,        // обычное окно: рамка, кнопка закрытия, сворачивание
        CW_USEDEFAULT, CW_USEDEFAULT, // позицию выберет Windows
        static_cast<int>(config.width),
        static_cast<int>(config.height),
        /*hwndParent=*/nullptr,
        /*hMenu=*/nullptr,
        GetModuleHandle(nullptr),
        this);

    if (hwnd_ == nullptr) {
        LogWrite(LogLevel::Error,
                 "CreateWindowExW failed (Win32 error " + std::to_string(GetLastError()) + ")");
        return false;
    }

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);

    LogWrite(LogLevel::Info,
             "Window created: " + std::to_string(width_) + "x" + std::to_string(height_));
    return true;
}

void Window::Shutdown()
{
    if (hwnd_ != nullptr) {
        // Уничтожение окна генерирует WM_DESTROY -> PostQuitMessage.
        // Для нас это безопасно: цикл уже завершился или завершается.
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    shouldClose_ = false;
}

bool Window::ProcessMessages()
{
    // PeekMessage — неблокирующая проверка: забираем всё, что накопилось в очереди,
    // но не ждём сообщений. Это и есть message pump игрового цикла:
    // если сообщений нет — сразу возвращаемся к логике кадра.
    MSG message {};
    while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
            // Окно уничтожено (PostQuitMessage вызван) — пора выйти из цикла.
            return false;
        }

        TranslateMessage(&message); // клавиатурные коды -> символьные сообщения (WM_CHAR)
        DispatchMessage(&message);  // доставка в WndProc окна
    }
    return true;
}

void Window::SetTitle(const std::wstring& title)
{
    SetWindowTextW(hwnd_, title.c_str());
}

bool Window::ConsumeResize(uint32_t& width, uint32_t& height)
{
    if (!resizePending_) {
        return false;
    }
    resizePending_ = false;
    width = pendingWidth_;
    height = pendingHeight_;
    return true;
}

bool Window::ConsumeMouseDelta(float& deltaX, float& deltaY)
{
    if (mouseDeltaX_ == 0.0f && mouseDeltaY_ == 0.0f) {
        return false;
    }
    deltaX = mouseDeltaX_;
    deltaY = mouseDeltaY_;
    mouseDeltaX_ = 0.0f;
    mouseDeltaY_ = 0.0f;
    return true;
}

float Window::ConsumeWheelDelta()
{
    const float notches = wheelNotches_;
    wheelNotches_ = 0.0f;
    return notches;
}

LRESULT CALLBACK Window::WndProcThunk(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // Win32 вызывает обработчик как обычную функцию — объекта Window она не видит.
    // Поэтому при создании окна (WM_NCCREATE) сохраняем указатель на объект
    // в пользовательских данных окна, а дальше достаём его из каждого сообщения.
    Window* window = nullptr;

    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        window = static_cast<Window*>(createStruct->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(window));
    } else {
        window = reinterpret_cast<Window*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
    }

    if (window != nullptr) {
        return window->WndProc(hWnd, msg, wParam, lParam);
    }

    // До WM_NCCREATE объект ещё не привязан — стандартная обработка.
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

LRESULT Window::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // Внешний обработчик (ImGui) видит сообщения ПЕРВЫМ: UI должен получать
    // все события, чтобы отслеживать наведение и взаимодействие. Если он
    // поглотил сообщение — наша логика его уже не обрабатывает.
    if (messageHandler_ && messageHandler_(hWnd, msg, wParam, lParam)) {
        return 0;
    }

    switch (msg) {
    case WM_SIZE:
        // lParam: LOWORD — новая ширина, HIWORD — новая высота (в пикселях).
        width_ = static_cast<uint32_t>(LOWORD(lParam));
        height_ = static_cast<uint32_t>(HIWORD(lParam));

        // Запоминаем resize для приложения (App::Run опросит через ConsumeResize).
        // Размер 0 = окно свёрнуто в панель задач — такой resize игнорируем.

        if (width_ > 0 && height_ > 0) {
            pendingWidth_ = width_;
            pendingHeight_ = height_;
            resizePending_ = true;
        }
        return 0;

    case WM_KEYDOWN:
        // ESC — закрыть окно (основной способ выхода на M0, помимо крестика).
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hWnd);
            return 0;
        }
        break;

    // --- Мышь (M2) ---

    case WM_LBUTTONDOWN:
        mouseLeftDown_ = true;
        // Захват мыши: пока кнопка зажата, WM_MOUSEMOVE приходит даже когда
        // курсор вышел за пределы окна — «перетаскивание» камеры не рвётся.
        SetCapture(hWnd);
        return 0;

    case WM_LBUTTONUP:
        mouseLeftDown_ = false;
        ReleaseCapture();
        return 0;

    case WM_MOUSEMOVE: {
        // lParam — текущие ЭКРАННЫЕ координаты курсора (GET_X_LPARAM/GET_Y_LPARAM).
        const int mouseX = GET_X_LPARAM(lParam);
        const int mouseY = GET_Y_LPARAM(lParam);

        if (hasLastMousePos_) {
            // Копим дельту; игра забирает её один раз за кадр (ConsumeMouseDelta).
            mouseDeltaX_ += static_cast<float>(mouseX - lastMouseX_);
            mouseDeltaY_ += static_cast<float>(mouseY - lastMouseY_);
        }
        lastMouseX_ = mouseX;
        lastMouseY_ = mouseY;
        hasLastMousePos_ = true;
        return 0;
    }

    case WM_MOUSEWHEEL: {
        // HIWORD(wParam) — знак * 120 на щелчок колеса (WHEEL_DELTA = 120).
        // Копим щелчки; ConsumeWheelDelta забирает их по одному разу за кадр.
        const short wheelDelta = static_cast<short>HIWORD(wParam);
        wheelNotches_ += static_cast<float>(wheelDelta) / 120.0f;
        return 0;
    }

    case WM_CLOSE:
        // Пользователь нажал крестик — уничтожаем окно (получим WM_DESTROY).
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        shouldClose_ = true;
        PostQuitMessage(0); // сигнал для ProcessMessages: пора завершать цикл
        return 0;
    }

    // Все остальные сообщения обрабатывает Windows по умолчанию.
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

} // namespace dsim