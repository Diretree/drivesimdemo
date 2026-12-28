#include <Engine/Audio/SoundFrame.h>

int main()
{
    const DirectX::XMFLOAT3 right {1, 0, 0};
    dsim::SpatialMix near, far, behind;
    near.Add({5, 0, 0}, right, 30);
    far.Add({25, 0, 0}, right, 30);
    behind.Add({5, 0, 0}, {-1, 0, 0}, 30);
    if (!(near.Gain() > far.Gain() && far.Gain() > 0)) return 1;
    if (!(near.Pan() > 0.9f && behind.Pan() == -near.Pan())) return 2;
    near.Add({-5, 0, 0}, right, 30);
    if (std::abs(near.Pan()) > 0.001f || near.Gain() > 1) return 3;

    dsim::SoundFrame frame;
    frame.birds.Add({60, 0, 0}, right, 55);
    if (frame.birds.Gain() != 0 || frame.birds.Pan() != 0) return 4;
    frame.birds = near;
    if (frame.BirdGain() != 0) return 5;
    frame.daylight = 1;
    if (!(frame.BirdGain() > 0)) return 6;
    frame.rain = 1;
    if (frame.BirdGain() != 0) return 7;

    frame.vehicle = 1;
    frame.pavement = 1;
    frame.wetness = 1;
    if (frame.Rolling() != 0 || frame.Spray() != 0) return 8;
    frame.speed = 11;
    frame.rain = 0; // после дождя покрытие ещё мокрое
    if (frame.Spray() != 0.5f) return 9;
    frame.speed = -11;
    frame.pavement = 0.5f;
    if (frame.Spray() != 0.25f) return 10;
    frame.wetness = 0;
    if (frame.Spray() != 0 || frame.Rolling() == 0) return 11;
}
