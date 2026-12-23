#pragma once
namespace pact {
enum class Effect : unsigned {
    Shoot = 1,
    Dash = 2,
    Parry = 4,
    Reflect = 8,
    Hurt = 16,
    Kill = 32,
    Nova = 64,
    Breach = 128,
    Heal = 256,
    Signed = 512,
    Laser = 1024,
    Victory = 2048,
    Death = 4096,
    Perfect = 8192,
    Warning = 16384,
    Amend = 32768,
    Upgrade = 65536
};
}
