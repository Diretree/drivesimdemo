# NVIDIA PhysX 5.13.0

- [Исходники NVIDIA](https://github.com/NVIDIA-Omniverse/PhysX/tree/f87feb8a733d81fe168e427656bdcc11be104187/physx),
  ревизия `f87feb8a733d81fe168e427656bdcc11be104187`.
- [Apache License 2.0](LICENSE.md), текст из `physx/LICENSE.md`.
  При распространении сохраняем лицензию и применимые уведомления.
  Юридическая проверка коммерческой поставки не проводилась.
- CMake `FetchContent` проверяет SHA-256 архива и собирает статический CPU SDK
  и три модуля `snippets/snippetvehiclecommon` (base, physxintegration,
  enginedrivetrain) без изменений. Это готовая последовательность компонентов
  автомобиля PhysX. Код рендера, сериализация примеров и CUDA не используются.
- Для настройки без сети укажите `-DFETCHCONTENT_SOURCE_DIR_PHYSXSDK=...`
  с путём к корню распакованного архива (родитель каталога `physx`).
