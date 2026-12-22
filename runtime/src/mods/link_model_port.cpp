// SPDX-License-Identifier: MPL-2.0
// (this fork) A custom Link model's own parts in the port (link_model.h): parts.json and the masks of the content mod
// in use, the labels made on a worker thread and cached beside the colour masks, and each save file's look on a model
// (mods/link-appearance/looks/<model>-file<N>.json).
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>

#include "../gfx/renderer.h"
#include "../guest_reads.h"
#include "../platform/host.h"
#include "../runtime.h"
#include "content.h"
#include "guest_png.h"
#include "link_model.h"

namespace link_model {
namespace fs = std::filesystem;
namespace {
constexpr const char* kFolder = "/vol/content/Common/Pack/link-masks/";
bool g_read = false;
std::unique_ptr<Model> g_model;
std::string g_json;
std::mutex g_mu;
std::shared_ptr<const std::vector<Labels>> g_labels;
std::atomic<int> g_state{0};  // 0 not started, 1 running, 2 ready, 3 failed

std::vector<uint8_t> read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}
bool write_file(const std::string& path, const void* data, size_t n) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string temporary = path + ".new";
    {
        std::ofstream f(temporary, std::ios::binary | std::ios::trunc);
        f.write(static_cast<const char*>(data), std::streamsize(n));
        f.flush();
        if (!f) return false;
    }
    if (host::replace_file(temporary, path)) return true;  // (the Switch does not rename over a file)
    fs::remove(temporary, ec);
    return false;
}

void work(Model m, std::string json, std::string pack) {
    const auto t0 = std::chrono::steady_clock::now();
    auto fail = [&](const std::string& why) {
        LOG("[appearance] %s: its parts can't be colored by their masks (%s); the automatic areas are used", m.name.c_str(), why.c_str());
        g_state = 3;
    };
    try {
        std::vector<std::vector<std::vector<uint8_t>>> files(m.textures.size());
        std::error_code ec;
        uint64_t key = link_masks::hash_bytes(reinterpret_cast<const uint8_t*>(json.data()), json.size());
        const std::string size = std::to_string((unsigned long long)fs::file_size(pack, ec)) + ":" +
                                 std::to_string((long long)fs::last_write_time(pack, ec).time_since_epoch().count());
        key ^= link_masks::hash_bytes(reinterpret_cast<const uint8_t*>(size.data()), size.size()) * 3;
        for (size_t t = 0; t < m.textures.size(); t++)
            for (const MaskFile& f : m.textures[t].masks) {
                const std::string at = mods::content::replacement(kFolder + f.file);
                files[t].push_back(at.empty() ? std::vector<uint8_t>{} : read_file(at));
                if (files[t].back().empty()) return fail(f.file + " is missing");
                key = (key ^ link_masks::hash_bytes(files[t].back().data(), files[t].back().size())) * 0x100000001b3ull;
            }
        char name[48];
        snprintf(name, sizeof name, "%016llx-parts.bin", (unsigned long long)key);
        const std::string cache = host::config_dir() + "/link_masks/" + name;
        auto made = std::make_shared<std::vector<Labels>>();
        const bool cached = unpack_labels(read_file(cache), *made) && made->size() == m.textures.size();
        if (!cached) {
            made->clear();
            const link_masks::Bytes bfres = link_masks::bfres_of_szs(link_masks::sarc_member(pack, "Link.szs"));
            for (size_t t = 0; t < m.textures.size(); t++) {
                link_masks::RawTexture raw;
                if (!link_masks::raw_texture(bfres, m.textures[t].name, raw)) return fail(m.textures[t].name + " is not in Link's model");
                std::vector<MaskPixels> masks;
                for (const auto& file : files[t]) {
                    const guestmods::hud::Pixels p = guestmods::hud::decode_png(file);
                    masks.push_back(mask_of(p.width, p.height, p.rgba));
                }
                made->push_back(label(raw, m.textures[t], masks));
            }
            const std::vector<uint8_t> data = pack_labels(*made);
            if (!write_file(cache, data.data(), data.size())) LOG("[appearance] %s could not be written: the parts are made again next time", name);
        }
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_labels = made;
        }
        g_state = 2;
        LOG("[appearance] %s: the masks of %zu textures ready in %.0f ms (%s)", m.name.c_str(), made->size(),
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), cached ? "cached" : "made");
    } catch (const std::exception& e) {
        fail(e.what());
    }
}

std::string looks_folder() { return host::config_dir() + "/mods/link-appearance/looks"; }
std::string look_path(const std::string& id, int file) { return looks_folder() + "/" + id + "-file" + std::to_string(file + 1) + ".json"; }
}  // namespace

const Model* active() {
    if (g_read) return g_model.get();
    if (link_masks::pack_path().empty()) return nullptr;  // (the mods' files are in place once the game reads its own)
    g_read = true;
    const std::string at = mods::content::replacement(std::string(kFolder) + "parts.json");
    if (at.empty()) return nullptr;
    const std::vector<uint8_t> bytes = read_file(at);
    g_json.assign(bytes.begin(), bytes.end());
    auto m = std::make_unique<Model>();
    std::string why;
    if (!parse(g_json, *m, why)) {
        LOG("[appearance] %s is not used: %s", at.c_str(), why.c_str());
        return nullptr;
    }
    LOG("[appearance] Link's model: %s, %zu parts in the hero's clothes, %zu in the casual ones", m->name.c_str(), m->rows[0].size(), m->rows[1].size());
    link_appearance::set_extra_ids(m->extra_ids);
    g_model = std::move(m);
    return g_model.get();
}

const std::vector<Labels>* labels() {
    const Model* m = active();
    if (!m) return nullptr;
    if (g_state == 0) {
        g_state = 1;
        std::thread(work, *m, g_json, link_masks::pack_path()).detach();
    }
    if (g_state != 2) return nullptr;
    std::lock_guard<std::mutex> lk(g_mu);
    return g_labels.get();  // (kept for good once made)
}
bool labels_failed() { return g_state == 3; }

void clothes(int worn) {
    const Model* m = active();
    if (!m || m->casual_only.empty()) return;
    // Link.bfres in memory: searched on a thread (it is in the game's heap on a 256-byte boundary, as link_appearance_port.cpp)
    static std::atomic<int> state{0};  // 0 to find, 1 searching, 2 found, 3 not there yet
    static std::atomic<uint32_t> base{0};
    static int wait = 0, shown = -1;
    static bool told = false;
    const size_t head = m->file_head.size();
    int s = state.load(std::memory_order_acquire);
    if (s == 1) return;
    if (s == 2 && !guest_reads::same(mem::ptr(0), base.load(), m->file_head.data(), head)) s = 0, shown = -1;  // (moved, or a save state)
    if (s != 2) {
        if (s == 3 && wait-- > 0) return;
        wait = worn < 0 ? 120 : 15;  // (frames until the next search: few while the game still loads)
        state = 1;
        std::thread([m, head] {
            // (keeps out of memory a file is being read into: on the Switch only looking there ends the game)
            const uint32_t found = guest_reads::find(mem::ptr(0), mem::kMem2Start, mem::kMem2End, 0x100, m->file_head.data(), head);
            if (found) LOG("[appearance] %s: Link.bfres found at %08X", m->name.c_str(), found);
            base = found;
            state.store(found ? 2 : 3, std::memory_order_release);
        }).detach();
        return;
    }
    if (worn < 0) return;  // no Link now: his model as it is (it may still be being unpacked)
    const bool casual = worn == 1;
    bool changed = false;
    for (const CasualOnly& p : m->casual_only) {
        const uint32_t at = base.load() + p.offset;
        if (at < mem::kMem2Start || p.list.size() > mem::kMem2End - at) continue;
        if (!set_casual_only(static_cast<uint8_t*>(mem::ptr(at)), p, casual)) continue;
        render::invalidate(1, at, uint32_t(p.list.size()));  // (attribute buffers, as GX2Invalidate)
        changed = true;
    }
    if (!told || shown != int(casual)) {
        size_t n = 0;
        for (const CasualOnly& p : m->casual_only) n += p.list.size() / 12;
        LOG("[appearance] %s: %s clothes, %zu casual-only triangles %s (Link.bfres at %08X%s)", m->name.c_str(), casual ? "casual" : "hero's", n,
            casual ? "shown" : "hidden", base.load(), changed ? "" : ", already so");
        told = true;
    }
    shown = int(casual);
}

std::array<Look, 3> read_looks(const Model& m) {
    std::array<Look, 3> out;
    for (int f = 0; f < 3; f++) {
        const std::string path = look_path(m.id, f);
        std::vector<uint8_t> b = read_file(path);
        if (b.empty()) continue;
        if (!parse_look(std::string(b.begin(), b.end()), m, out[size_t(f)])) LOG("[appearance] %s is not read (left as it is)", path.c_str());
        else LOG("[appearance] save file %d on %s: %s", f + 1, m.name.c_str(), link_appearance::to_text(out[size_t(f)]).c_str());
    }
    return out;
}

void save_look(int file, const Look& l) {
    const Model* m = g_model.get();
    if (!m || file < 0 || file > 2) return;
    const std::string path = look_path(m->id, file);
    if (l.empty()) {
        std::error_code ec;
        if (fs::remove(path, ec)) LOG("[appearance] save file %d on %s: back to the model's own colors", file + 1, m->name.c_str());
        return;
    }
    const std::string text = look_text(l, *m, file);
    if (write_file(path, text.data(), text.size())) LOG("[appearance] save file %d on %s saved: %s", file + 1, m->name.c_str(), link_appearance::to_text(l).c_str());
    else LOG("[appearance] save file %d on %s could not be saved (%s)", file + 1, m->name.c_str(), path.c_str());
}

void clear_looks(int file) {
    std::error_code ec;
    const std::string tail = "-file" + std::to_string(file + 1) + ".json";
    std::vector<fs::path> gone;
    for (fs::directory_iterator it(looks_folder(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::string n = it->path().filename().string();
        if (n.size() > tail.size() && n.compare(n.size() - tail.size(), tail.size(), tail) == 0) gone.push_back(it->path());
    }
    for (const fs::path& p : gone) {
        fs::remove(p, ec);
        LOG("[appearance] a new game saved over save file %d: %s cleared", file + 1, p.filename().string().c_str());
    }
}
}  // namespace link_model
