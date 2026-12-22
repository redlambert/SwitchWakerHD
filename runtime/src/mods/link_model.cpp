// SPDX-License-Identifier: MPL-2.0
// (this fork) A custom Link model's own parts: the pure parts (link_model.h).
#include "link_model.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "../runtime.h"
#include "mod_json.h"

namespace link_model {
namespace page = link_appearance::page;
using link_appearance::slot_id;
using link_appearance::slot_of;
namespace {
bool hex_rgb(std::string hex, uint32_t& rgb) {
    if (!hex.empty() && hex[0] == '#') hex.erase(0, 1);
    if (hex.size() != 6 || hex.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) return false;
    return rgb = uint32_t(strtoul(hex.c_str(), nullptr, 16)), true;
}
std::string hex_of(uint32_t rgb) {
    char h[8];
    snprintf(h, sizeof h, "%06X", unsigned(rgb & 0xFFFFFF));
    return h;
}
int extra_slot(const Model& m, const std::string& id) {
    const auto it = std::find(m.extra_ids.begin(), m.extra_ids.end(), id);
    return it == m.extra_ids.end() ? -1 : kSlots + int(it - m.extra_ids.begin());
}
}  // namespace

std::string part_key(const std::string& name) {
    std::string out, word;
    auto end = [&] {
        if (word.size() > 3 && word.back() == 's') word.pop_back();
        if (!word.empty()) out += (out.empty() ? "" : " ") + word;
        word.clear();
    };
    for (unsigned char c : name) {
        if (c == ' ' || c == '-' || c == '_') end();
        else word += char(c >= 'A' && c <= 'Z' ? c + 32 : c);
    }
    return end(), out;
}

bool default_slot(const std::string& name, Slot& out) {
    std::string k = part_key(name);
    if (k == "belt buckle") k = "buckle";
    for (int i = 0; i < kSlots; i++)
        if (k == part_key(slot_id(Slot(i)))) return out = Slot(i), true;
    return false;
}

std::string part_id(const std::string& name) {
    std::string out;
    for (unsigned char c : name) {
        if (c >= 'A' && c <= 'Z') out += char(c + 32);
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += char(c);
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

bool Model::original(Slot s, bool casual, uint32_t& rgb) const {
    for (int k = 0; k < 2; k++)
        for (const Row& r : rows[size_t(casual ? 1 - k : k)])
            if (r.slot == s) return rgb = r.rgb, true;
    return false;
}

bool parse(const std::string& json, Model& out, std::string& why) {
    Model m;
    mods::json::Value v;
    try {
        v = mods::json::parse(json);
    } catch (const std::exception& e) {
        return why = e.what(), false;
    }
    m.id = part_id(v.get("id").string()), m.name = v.get("name").string();
    if (m.id.empty()) return why = "no id", false;
    auto slot_for = [&](const std::string& name, Slot& s) {
        if (default_slot(name, s)) return true;
        const std::string id = part_id(name);
        if (id.empty()) return false;
        int at = extra_slot(m, id);
        if (at < 0) {
            if (kSlots + int(m.extra_ids.size()) >= kMaxSlots) return false;
            m.extra_ids.push_back(id), at = kSlots + int(m.extra_ids.size()) - 1;
        }
        return s = Slot(at), true;
    };
    static constexpr const char* kClothes[2] = {"hero", "casual"};
    for (int c = 0; c < 2; c++) {
        std::vector<Row>& rows = m.rows[size_t(c)];
        for (const auto& p : v.get("clothes").get(kClothes[c]).array) {
            Row r;
            r.label = p.get("name").string();
            if (r.label.empty() || !hex_rgb(p.get("color").string(), r.rgb)) return why = "a part without a name or an RRGGBB color", false;
            if (!slot_for(r.label, r.slot)) return why = "too many parts (" + r.label + ")", false;
            if (std::any_of(rows.begin(), rows.end(), [&](const Row& o) { return o.slot == r.slot; })) return why = "two parts are the same (" + r.label + ")", false;
            rows.push_back(r);
        }
        if (rows.empty()) return why = std::string("no parts for the ") + kClothes[c] + " clothes", false;
        // the 8 default areas first, in their order; the rest as the author lists them
        std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return std::min(int(a.slot), kSlots) < std::min(int(b.slot), kSlots); });
    }
    for (const auto& [name, list] : v.get("masks").object) {
        Texture t;
        t.name = name;
        for (const auto& f : list.array) {
            MaskFile k;
            k.file = f.get("file").string();
            if (k.file.empty() || k.file.find("..") != std::string::npos || k.file.find('/') != std::string::npos) return why = "a mask without a file name", false;
            const std::string part = f.get("part").string();
            if (part.empty() || !slot_for(part, k.slot) || !m.original(k.slot, name == "linktexbci4", k.base)) return why = "a mask of an unknown part (" + part + ")", false;
            t.masks.push_back(k);
        }
        if (!t.masks.empty()) m.textures.push_back(t);
    }
    if (m.textures.empty()) return why = "no masks", false;
    for (const auto& s : v.get("shades").array) {
        const std::string part = s.get("part").string(), texture = s.get("texture").string();
        const auto t = std::find_if(m.textures.begin(), m.textures.end(), [&](const Texture& x) { return x.name == texture; });
        const auto &size = s.get("size").array, &area = s.get("area").array;
        Shade k;
        bool ok = t != m.textures.end() && t->shades.size() < 8 && size.size() == 2 && area.size() == 4 && hex_rgb(s.get("color").string(), k.rgb) &&
                  default_slot(part, k.slot) && std::any_of(t->masks.begin(), t->masks.end(), [&](const MaskFile& f) { return f.slot == k.slot; });
        for (size_t i = 0; ok && i < 4; i++) {
            const double whole = size[i % 2].number, at = area[i].number;
            ok = whole >= 1 && at >= 0 && at <= whole && (i < 2 || at > area[i - 2].number);
            if (ok) k.area[i] = uint32_t(std::lround(at / whole * 65536));
        }
        if (!ok) return why = "a bad shade (" + part + ")", false;
        t->shades.push_back(k);
    }
    const auto& hidden = v.get("casual_only");
    const std::string head = hidden.get("head").string();
    if (!hidden.get("shapes").array.empty()) {
        if (head.size() != 128 || head.find_first_not_of("0123456789abcdef") != std::string::npos) return why = "casual_only without Link.bfres's head", false;
        for (size_t i = 0; i < 64; i++) m.file_head.push_back(uint8_t(strtoul(head.substr(2 * i, 2).c_str(), nullptr, 16)));
        for (const auto& s : hidden.get("shapes").array) {
            CasualOnly p;
            p.shape = s.get("shape").string();
            const double at = s.get("offset").number, corners = s.get("vertices").number;
            const auto& list = s.get("indices").array;
            if (at < 64 || at > double(0x4000000) || uint32_t(at) % 4 || list.empty() || list.size() % 3 || list.size() > 30000) return why = "a bad casual_only shape (" + p.shape + ")", false;
            p.offset = uint32_t(at);
            for (const auto& n : list) {
                if (n.type != mods::json::Value::Number || n.number < 0 || n.number >= corners) return why = "a bad casual_only list (" + p.shape + ")", false;
                const uint32_t x = uint32_t(n.number);
                for (int k = 24; k >= 0; k -= 8) p.list.push_back(uint8_t(x >> k));
            }
            m.casual_only.push_back(std::move(p));
        }
    }
    return out = std::move(m), true;
}

bool set_casual_only(uint8_t* list, const CasualOnly& piece, bool shown) {
    if (shown) {
        if (!memcmp(list, piece.list.data(), piece.list.size())) return false;
        memcpy(list, piece.list.data(), piece.list.size());
        return true;
    }
    if (std::all_of(list, list + piece.list.size(), [](uint8_t b) { return b == 0; })) return false;
    memset(list, 0, piece.list.size());
    return true;
}

MaskPixels mask_of(uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba) {
    MaskPixels p;
    if (!w || !h || rgba.size() < size_t(w) * h * 4) return p;
    p.width = w, p.height = h, p.on.resize(size_t(w) * h);
    for (size_t i = 0; i < p.on.size(); i++) p.on[i] = rgba[4 * i] > 127 && rgba[4 * i + 1] < 128 && rgba[4 * i + 2] < 128 && rgba[4 * i + 3] > 127;
    return p;
}

Labels label(const link_masks::RawTexture& t, const Texture& what, const std::vector<MaskPixels>& masks) {
    Labels out;
    out.texture = what.name;
    std::vector<uint8_t> level0(size_t(t.width) * t.height, 0);
    for (size_t k = 0; k < what.masks.size() && k < masks.size(); k++) {
        const MaskPixels& p = masks[k];
        if (p.on.empty()) continue;
        const uint8_t code = uint8_t(int(what.masks[k].slot) + 1);
        for (uint32_t y = 0; y < t.height; y++) {
            const uint32_t my = std::min(p.height - 1, uint32_t((uint64_t(2 * y + 1) * p.height) / (2 * uint64_t(t.height))));
            for (uint32_t x = 0; x < t.width; x++) {
                const uint32_t mx = std::min(p.width - 1, uint32_t((uint64_t(2 * x + 1) * p.width) / (2 * uint64_t(t.width))));
                if (p.on[size_t(my) * p.width + mx]) level0[size_t(y) * t.width + x] = code;
            }
        }
        out.base[size_t(what.masks[k].slot)] = what.masks[k].base;
        out.slots |= 1u << int(what.masks[k].slot);
    }
    for (size_t k = 0; k < what.shades.size(); k++) {  // (over the masks: the author's mask of the part covers the spot too)
        const Shade& s = what.shades[k];
        for (uint32_t y = 0; y < t.height; y++) {
            const uint64_t v = uint64_t(2 * y + 1) * 65536 / (2 * uint64_t(t.height));
            for (uint32_t x = 0; v >= s.area[1] && v < s.area[3] && x < t.width; x++) {
                const uint64_t u = uint64_t(2 * x + 1) * 65536 / (2 * uint64_t(t.width));
                if (u >= s.area[0] && u < s.area[2]) level0[size_t(y) * t.width + x] = uint8_t(kMaxSlots + 1 + int(k));
            }
        }
        out.shades.push_back({uint32_t(s.slot), s.rgb});
    }
    out.endpoints = link_masks::label_by_place(t, level0, kMaxSlots + 1 + int(out.shades.size()), &out.mixed);
    return out;
}

uint32_t shade_of(uint32_t want, uint32_t part_base, uint32_t shade_base) {
    auto top = [](uint32_t c) { return std::max({c >> 16 & 255, c >> 8 & 255, c & 255}); };
    const double k = std::min(1.0, double(top(shade_base)) / std::max(1u, top(part_base)));
    uint32_t out = 0;
    for (int i = 16; i >= 0; i -= 8) out |= uint32_t(std::lround((want >> i & 255) * k)) << i;
    return out;
}

std::vector<link_masks::Move> moves_of(const Look& look, const Model& m, const Labels* parts, const link_masks::Mask& mask) {
    std::vector<link_masks::Move> v(kMaxSlots + 1);
    if (parts) {
        for (int i = 0; i < kMaxSlots; i++)
            if (look.has(Slot(i)) && (parts->slots >> i & 1)) v[size_t(i) + 1] = {true, parts->base[size_t(i)], look.colour(Slot(i))};
        for (const LabelShade& s : parts->shades) {
            const Slot slot = Slot(s.slot);
            const bool on = s.slot < uint32_t(kMaxSlots) && look.has(slot);
            v.push_back(on ? link_masks::Move{true, s.rgb, shade_of(look.colour(slot), parts->base[s.slot], s.rgb)} : link_masks::Move{});
        }
        return v;
    }
    for (int i = 0; i < kSlots; i++)
        if (look.has(Slot(i)))
            for (uint8_t p : link_appearance::parts_of(Slot(i)))
                if (uint32_t base = mask.base_rgb[p]) {
                    m.original(Slot(i), false, base);
                    v[p] = {true, base, look.colour(Slot(i))};
                }
    return v;
}

namespace {
constexpr uint32_t kLabelsVersion = 2;  // 2: the shades
void put32(std::vector<uint8_t>& b, uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i))); }
}  // namespace
std::vector<uint8_t> pack_labels(const std::vector<Labels>& all) {
    std::vector<uint8_t> b = {'W', 'W', 'L', 'P'};
    put32(b, kLabelsVersion), put32(b, uint32_t(all.size()));
    for (const Labels& l : all) {
        put32(b, uint32_t(l.texture.size())), b.insert(b.end(), l.texture.begin(), l.texture.end());
        put32(b, l.slots);
        for (uint32_t c : l.base) put32(b, c);
        put32(b, uint32_t(l.endpoints.size())), b.insert(b.end(), l.endpoints.begin(), l.endpoints.end());
        put32(b, uint32_t(l.mixed.size()));
        for (const link_masks::Mixed& x : l.mixed) put32(b, x.block), b.insert(b.end(), x.codes.begin(), x.codes.end());
        put32(b, uint32_t(l.shades.size()));
        for (const LabelShade& s : l.shades) put32(b, s.slot), put32(b, s.rgb);
    }
    put32(b, uint32_t(link_masks::hash_bytes(b.data(), b.size())));  // a file cut short is made again
    return b;
}
bool unpack_labels(const std::vector<uint8_t>& b, std::vector<Labels>& out) {
    out.clear();
    if (b.size() < 16 || memcmp(b.data(), "WWLP", 4)) return false;
    size_t at = 4;
    bool ok = true;
    const size_t end = b.size() - 4;
    auto u32 = [&]() -> uint32_t {
        if (at + 4 > b.size()) return ok = false, 0;
        const uint32_t v = uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
        return at += 4, v;
    };
    at = end;
    if (u32() != uint32_t(link_masks::hash_bytes(b.data(), end))) return false;
    at = 4;
    if (u32() != kLabelsVersion) return false;
    const uint32_t n = u32();
    for (uint32_t i = 0; i < n && ok; i++) {
        Labels l;
        uint32_t k = u32();
        if (!ok || at + k > end) return false;
        l.texture.assign(b.begin() + long(at), b.begin() + long(at + k)), at += k;
        l.slots = u32();
        for (uint32_t& c : l.base) c = u32();
        k = u32();
        if (!ok || at + k > end) return false;
        l.endpoints.assign(b.begin() + long(at), b.begin() + long(at + k)), at += k;
        k = u32();
        if (!ok || k > (end - at) / 20) return false;
        l.mixed.resize(k);
        for (link_masks::Mixed& x : l.mixed) {
            x.block = u32();
            if (2 * size_t(x.block) + 1 >= l.endpoints.size()) return false;
            memcpy(x.codes.data(), &b[at], 16), at += 16;
        }
        k = u32();
        if (!ok || k > 8) return false;
        l.shades.resize(k);
        for (LabelShade& s : l.shades) s.slot = u32(), s.rgb = u32();
        out.push_back(std::move(l));
    }
    return ok && at == end;
}

// ---------------------------------------------------------------- outfits
std::vector<Outfit> parse_outfits(const std::string& text, const char* source, const Model* m) {
    std::vector<Outfit> out;
    mods::json::Value v;
    try {
        v = mods::json::parse(text);
    } catch (const std::exception& e) {
        LOG("[appearance] %s is not read: %s", source, e.what());
        return out;
    }
    for (const auto& o : v.get("outfits").array) {
        Outfit outfit;
        outfit.name = o.get("name").string();
        // (Dec 20 2026) a name saved before the 14-character limit is cut to 14, never left out (leaving it out would
        // drop the outfit from my-outfits.json at the next save)
        if (page::utf8_length(outfit.name) > page::kNameMax) {
            const std::string cut = page::utf8_prefix(outfit.name, page::kNameMax);
            LOG("[appearance] %s: outfit name \"%s\" cut to \"%s\" (at most %zu characters)", source,
                outfit.name.c_str(), cut.c_str(), page::kNameMax);
            outfit.name = cut;
        }
        bool ok = !outfit.name.empty();
        for (const auto& [id, colour] : o.get("colours").object) {
            Slot s;
            uint32_t rgb = 0;
            if (!slot_of(id, s) || int(s) >= kSlots || !hex_rgb(colour.string(), rgb)) {
                ok = false;
                break;
            }
            outfit.look.put(s, rgb);
        }
        // each model's other parts; a bad colour is left out alone, the outfit stays
        for (const auto& [model, parts] : o.get("models").object)
            for (const auto& [id, colour] : parts.object) {
                uint32_t rgb = 0;
                if (!hex_rgb(colour.string(), rgb)) {
                    LOG("[appearance] %s: outfit \"%s\": %s's %s is no RRGGBB color", source, outfit.name.c_str(), model.c_str(), id.c_str());
                    continue;
                }
                outfit.models[model][id] = rgb;
                if (m && model == m->id)
                    if (const int s = extra_slot(*m, id); s >= 0) outfit.look.put(Slot(s), rgb);
            }
        if (!ok || (outfit.look.empty() && outfit.models.empty())) {
            LOG("[appearance] %s: outfit \"%s\" is left out (a name and RRGGBB colours of the areas)",
                source, outfit.name.c_str());
            continue;
        }
        if (int(out.size()) == page::kMaxOutfits) break;
        out.push_back(std::move(outfit));
    }
    LOG("[appearance] %zu outfit(s) from %s", out.size(), source);
    return out;
}

namespace {
std::string colours_text(const std::vector<std::pair<std::string, uint32_t>>& list) {
    std::string t = "{";
    for (size_t i = 0; i < list.size(); i++) t += (i ? ", " : "") + mods::json::quote(list[i].first) + ": \"" + hex_of(list[i].second) + "\"";
    return t + "}";
}
std::vector<std::pair<std::string, uint32_t>> default_colours(const Look& l) {
    std::vector<std::pair<std::string, uint32_t>> v;
    for (int k = 0; k < kSlots; k++)
        if (l.has(Slot(k))) v.push_back({slot_id(Slot(k)), l.colour(Slot(k))});
    return v;
}
}  // namespace

std::string outfits_text(const std::vector<Outfit>& all, const Model* m) {
    std::string text = "{\n  \"outfits\": [";
    bool any = false;
    for (const Outfit& o : all) {
        // (Dec 13 2026) Hero's Clothes (fixed) is never written: the page puts it first each time it opens
        if (o.fixed) continue;
        text += any ? ",\n    {" : "\n    {";
        any = true;
        text += "\"name\": " + mods::json::quote(o.name) + ", \"colours\": " + colours_text(default_colours(o.look));
        // the other models' parts as they were read; the model in play's from the look
        auto models = o.models;
        if (m) {
            auto& mine = models[m->id];
            for (size_t i = 0; i < m->extra_ids.size(); i++) {
                const Slot s = Slot(kSlots + int(i));
                if (o.look.has(s)) mine[m->extra_ids[i]] = o.look.colour(s);
                else mine.erase(m->extra_ids[i]);
            }
            if (mine.empty()) models.erase(m->id);
        }
        std::string parts;
        for (const auto& [id, list] : models)
            if (!list.empty()) parts += (parts.empty() ? "" : ", ") + mods::json::quote(id) + ": " + colours_text(std::vector<std::pair<std::string, uint32_t>>(list.begin(), list.end()));
        if (!parts.empty()) text += ",\n     \"models\": {" + parts + "}";
        text += "}";
    }
    return text + (any ? "\n  ]\n}\n" : "]\n}\n");
}

std::string look_text(const Look& l, const Model& m, int file) {
    std::vector<std::pair<std::string, uint32_t>> parts;
    for (size_t i = 0; i < m.extra_ids.size(); i++)
        if (const Slot s = Slot(kSlots + int(i)); l.has(s)) parts.push_back({m.extra_ids[i], l.colour(s)});
    return "{\n  \"format\": 1,\n  \"model\": " + mods::json::quote(m.id) + ",\n  \"file\": " + std::to_string(file + 1) +
           ",\n  \"colours\": " + colours_text(default_colours(l)) + ",\n  \"parts\": " + colours_text(parts) + "\n}\n";
}
bool parse_look(const std::string& text, const Model& m, Look& out) {
    out = Look{};
    mods::json::Value v;
    try {
        v = mods::json::parse(text);
    } catch (const std::exception&) {
        return false;
    }
    if (v.get("model").string() != m.id) return false;
    uint32_t rgb = 0;
    Slot s;
    for (const auto& [id, c] : v.get("colours").object)
        if (slot_of(id, s) && int(s) < kSlots && hex_rgb(c.string(), rgb)) out.put(s, rgb);
    for (const auto& [id, c] : v.get("parts").object)
        if (const int k = extra_slot(m, id); k >= 0 && hex_rgb(c.string(), rgb)) out.put(Slot(k), rgb);
    return true;
}
}  // namespace link_model
