#pragma once

#include <array>

namespace cowtaiko {

// CowTaiko's only skin is PyTaikoGreen. Nijiiro files may still be on
// disk but are never offered as a choice and are not downloaded. Installed
// skins are not update-checked unless opted in via config.
inline constexpr const char* kCowTaikoSkin = "PyTaikoGreen";
struct RequiredSkin {
    const char* name;
    const char* url;
    const char* parent; // "" for none
};

// No skin download URL in the public source tree: the distribution
// build / installer places the skin locally. Empty url = never
// auto-downloaded; a missing skin is reported, not fetched.
inline constexpr std::array<RequiredSkin, 1> kRequiredSkins{{
    {"PyTaikoGreen", "", ""},
}};

} // namespace cowtaiko
