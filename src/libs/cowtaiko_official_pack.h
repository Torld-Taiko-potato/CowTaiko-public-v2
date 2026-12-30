#pragma once

#include <filesystem>

#include "file/config.h"

namespace fs = std::filesystem;

// CowTaiko official charts, encrypted distribution:
// the official pack (.cowpack, AES-256-CBC+HMAC, see cowpack.h) is
// fetched from the URL in cowtaiko/official-pack.json ({"url": "..."}),
// which the distribution build / installer writes. The public source
// tree ships an empty URL, so auto-download is disabled there.
// The game downloads the still-encrypted pack into the official folder
// and decrypts it in memory only when a chart is loaded, so no plaintext
// chart/audio ever lands on disk from this route.
namespace cowtaiko {

    // Starts a background download of the official pack when the active
    // mode is Official and the pack is missing. No-op otherwise (already
    // present, already downloading, or no URL configured). Completion is
    // announced with a toast; song select picks the pack up on its next
    // root reload (mode switch / re-entry).
    void ensure_official_pack(const Config& config);

    // True while that background download is running.
    bool official_pack_downloading();

} // namespace cowtaiko
