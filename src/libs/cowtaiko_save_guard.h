#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// Tamper-evident checksums for CowTaiko's local save files
// (cowtaiko-local/story-save.json and cowtaiko-local/player-data.json).
//
// On save, an HMAC-SHA256 of the JSON (canonical compact form, without the
// checksum member itself) is stored in a "_checksum" member. The key is
// embedded in the exe, XOR-obfuscated like the .cowpack passphrase: this is
// obfuscation only, NOT DRM -- anyone who analyses the exe can recover the
// key and forge a checksum. It stops casual hand-editing, nothing more.
// The HMAC message is prefixed with the save "kind" so a story save cannot
// be swapped in as player data or vice versa.
//
// Loading distinguishes these cases:
//   Ok       checksum present and valid
//   Legacy   kept for API compatibility; no longer returned. A missing
//            checksum used to be accepted for migration, but that made
//            deleting "_checksum" a complete bypass, so it is now
//            treated as Tampered (the file is quarantined, not deleted).
//   Tampered checksum missing, wrong, or not a string
//
// On Tampered the caller must NOT apply the edited values, but the data is
// not thrown away: record_tamper() moves the file aside to
// "<name>.tampered" (never overwriting an earlier quarantine) and keeps the
// raw JSON plus a parsed snapshot in the owning module. That is deliberate
// headroom for the planned final-boss staging (docs/cowtaiko-story.md):
// the boss "hacking" the player's files, and the player fighting back by
// editing them, needs the tampered values to stay readable through
// tamper_record_for() / the modules' snapshot APIs instead of being
// silently reset. Detection state is sticky for the session: loading a
// fresh valid save afterwards does not clear the flag.
//
// Debug builds verify exactly like Release (the dev build is the one
// actually played, Cow coins included). Hand-editing while developing
// requires the explicit opt-in COWTAIKO_ALLOW_SAVE_EDIT=1 at launch;
// Release builds ignore that variable. Saving always writes a fresh
// checksum, so an edited-then-saved file verifies everywhere.

namespace cowtaiko::save_guard {

    enum class VerifyResult {
        Ok,
        Legacy,   // no longer returned (missing checksum is Tampered)
        Tampered, // "_checksum" missing or does not match
        Invalid,  // not parseable JSON / not an object
    };

    // kind: "story-save" or "player-data" (bound into the HMAC).
    VerifyResult verify(const std::string& kind, const std::string& json_text);

    // Returns json_text re-serialised (pretty) with a fresh "_checksum"
    // member, or an empty string when the input is not a JSON object.
    std::string sign(const std::string& kind, const std::string& json_text);

    struct TamperRecord {
        std::string kind;            // "story-save" / "player-data"
        fs::path original_path;      // where the tampered file was found
        fs::path quarantine_path;    // "<original>.tampered[-N]", empty if the move failed
        std::string raw_json;        // exact tampered file contents
    };

    // Quarantines the file at `path` (rename to "<path>.tampered", suffixing
    // -2, -3, ... when taken) and records it for later reference. Returns
    // the stored record. The original path is left absent so the next save
    // creates a fresh, signed file.
    const TamperRecord& record_tamper(const std::string& kind, const fs::path& path,
                                      const std::string& raw_json);

    bool any_tamper_detected();
    const std::vector<TamperRecord>& tamper_records();
    // Latest record for one kind, or nullptr when none was detected.
    const TamperRecord* tamper_record_for(const std::string& kind);

} // namespace cowtaiko::save_guard
