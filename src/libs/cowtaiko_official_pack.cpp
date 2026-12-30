#include "cowtaiko_official_pack.h"

#include <atomic>
#include <fstream>
#include <rapidjson/document.h>
#include <spdlog/spdlog.h>
#include <thread>

#include "cowpack.h"
#include "cowtaiko_mode.h"
#include "network/http.h"
#include "notify.h"

namespace cowtaiko {

    namespace {

        // No default URL in the public source tree: the distribution
        // build / installer writes cowtaiko/official-pack.json with the
        // real download URL. Empty means official-pack auto-download
        // is disabled (see pack_url() / ensure_official_pack()).
        constexpr const char* kDefaultPackUrl = "";

        std::atomic<bool> g_downloading{false};

        // cowtaiko/ sits next to the exe in distribution, but the dev exe
        // runs from build/bin: walk up like the story/unlock loaders.
        fs::path find_up(const fs::path& relative) {
            fs::path dir = fs::current_path();
            for (int i = 0; i < 4; ++i) {
                std::error_code ec;
                if (fs::exists(dir / relative, ec)) {
                    return dir / relative;
                }
                if (!dir.has_parent_path() || dir.parent_path() == dir) {
                    break;
                }
                dir = dir.parent_path();
            }
            return relative;
        }

        std::string pack_url() {
            const fs::path file = find_up(fs::path("cowtaiko") / "official-pack.json");
            std::ifstream in(file, std::ios::binary);
            if (in) {
                const std::string text{std::istreambuf_iterator<char>(in), {}};
                rapidjson::Document doc;
                doc.Parse(text.c_str());
                if (!doc.HasParseError() && doc.IsObject() && doc.HasMember("url") && doc["url"].IsString() &&
                    doc["url"].GetStringLength() > 0) {
                    return doc["url"].GetString();
                }
            }
            return kDefaultPackUrl;
        }

        void download_pack(std::string url, fs::path target) {
            std::error_code ec;
            fs::create_directories(target.parent_path(), ec);
            fs::path tmp = target;
            tmp += ".part";
            bool ok = false;
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                if (out) {
                    ok = http::download(url, out);
                    out.close();
                    ok = ok && out;
                }
            }
            // Verify before installing: a pack that fails its HMAC (or is
            // not a pack at all, e.g. a 404 page) must not replace a good
            // one or be scanned as songs. Decryption stays in memory.
            if (ok) {
                std::string error;
                ok = !cowpack::list_entries(tmp, &error).empty();
                if (!ok) {
                    spdlog::warn("CowTaiko official pack: downloaded file is not a valid pack: {}", error);
                }
            }
            if (ok) {
                fs::rename(tmp, target, ec);
                ok = !ec;
            }
            if (!ok) {
                fs::remove(tmp, ec);
                spdlog::warn("CowTaiko official pack: download failed from {}", url);
                notify("公式譜面のダウンロードに失敗しました");
            } else {
                spdlog::info("CowTaiko official pack: downloaded to {}", target.string());
                notify("公式譜面をダウンロードしました");
            }
            g_downloading = false;
        }

    } // namespace

    void ensure_official_pack(const Config& config) {
        if (current_mode(config) != CowTaikoMode::Official || g_downloading) {
            return;
        }
        if (config.paths.official_path.empty()) {
            return;
        }
        const fs::path target = config.paths.official_path.front() / "official.cowpack";
        std::error_code ec;
        if (fs::exists(target, ec)) {
            return;
        }
        const std::string url = pack_url();
        if (url.empty()) {
            return;
        }
        g_downloading = true;
        spdlog::info("CowTaiko official pack: downloading {} -> {}", url, target.string());
        notify("公式譜面をダウンロード中…");
        std::thread(download_pack, url, target).detach();
    }

    bool official_pack_downloading() {
        return g_downloading;
    }

} // namespace cowtaiko
