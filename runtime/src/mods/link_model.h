// SPDX-License-Identifier: MPL-2.0
// (this fork, Dec 21 2026) A custom Link model's own parts for Link's look (the dyer).
//
// A content mod that replaces Link's model can carry a folder content/Common/Pack/link-masks/ with parts.json and
// the model author's color masks (PNG, red: the part, white: not). With such a mod on, the dyer's Colors tab lists
// the model's own parts for the clothes Link wears, and each part is recolored through its mask instead of the
// automatic colour areas (link_masks.h). With no such mod on, nothing here does anything.
//
// parts.json: {"format": 1, "id": "tp-link", "name": "TP Link",
//   "clothes": {"hero": [{"name": "Tunic", "color": "4A5A39"}, ...], "casual": [...]},
//   "masks": {"linktexS3TC": [{"part": "Tunic", "file": "hero_Tunic.png"}, ...], "linktexbci4": [...], ...}}
// The colors are the author's own defaults: what the row shows untouched, and what a new colour is moved from.
//
// Slots: a part whose name is one of the 8 default areas' (case and a plural s ignored; "Belt Buckle" is the buckle)
// takes that area's slot, so it stays linked with default Link and every other model through the shared outfits. The
// rest take the slots from kSlots on, one per name, shared by the hero's and the casual clothes.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "link_appearance.h"
#include "link_appearance_page.h"
#include "link_masks.h"

namespace link_model {
using link_appearance::kMaxSlots;
using link_appearance::kSlots;
using link_appearance::Look;
using link_appearance::Slot;
using Outfit = link_appearance::page::Outfit;

struct Row { Slot slot; std::string label; uint32_t rgb = 0; };
struct MaskFile { Slot slot; std::string file; uint32_t base = 0; };
// (Dec 22 2026) A spot of a texture that is always a darker shade of a part and has no row of its own (parts.json "shades":
// the hair under TP Link's bangs). `rgb` is its own colour; with the part recoloured it is the part's new colour, darkened
// as much as `rgb` is darker than the part's own one. The spot is in 1/65536 of the texture: from (incl.), to (excl.)
struct Shade { Slot slot; uint32_t rgb = 0; std::array<uint32_t, 4> area{}; };
struct Texture { std::string name; std::vector<MaskFile> masks; std::vector<Shade> shades; };
// Pieces of the model that only the casual clothes show (parts.json "casual_only"): the last triangles of a shape's list in
// Link.bfres. The mods made for the GameCube hide them with see-through texels in the hero's clothes' texture; the HD game's
// shaders for Link never read that texture's alpha, so they came out black over the tunic (TP Link, Dec 21 2026)
struct CasualOnly { std::string shape; uint32_t offset = 0; std::vector<uint8_t> list; };  // offset in Link.bfres; big-endian u32 indices
struct Model {
    std::string id, name;
    std::vector<uint8_t> file_head;        // Link.bfres's first 64 bytes, to find it in memory (empty: nothing to hide)
    std::vector<CasualOnly> casual_only;
    std::vector<std::string> extra_ids;    // slot kSlots + i
    std::array<std::vector<Row>, 2> rows;  // 0 the hero's clothes, 1 the casual ones: the default areas' first, then the author's order
    std::vector<Texture> textures;
    // a slot's own colour in these clothes (else in the other ones); false: the model has no such part
    bool original(Slot s, bool casual, uint32_t& rgb) const;
};
// ---- pure parts (link_appearance_test) ----
std::string part_key(const std::string& name);  // "Belts and Pouches" -> "belt and pouche"; only for comparing names
bool default_slot(const std::string& name, Slot& out);
std::string part_id(const std::string& name);   // "Belts and Pouches" -> "belts-and-pouches"
bool parse(const std::string& json, Model& out, std::string& why);
// a shape's casual-only list as memory should hold it: its triangles, or none (every corner the same point). False: it did
bool set_casual_only(uint8_t* list, const CasualOnly& piece, bool shown);

// A texture's BC endpoints by slot (0 none, slot + 1, then kMaxSlots + 1 on: its shades), over the image then the mips
struct LabelShade { uint32_t slot = 0, rgb = 0; };
struct Labels {
    std::string texture;
    std::vector<uint8_t> endpoints;
    std::array<uint32_t, kMaxSlots> base{};
    uint32_t slots = 0;  // bit per slot
    std::vector<link_masks::Mixed> mixed;
    std::vector<LabelShade> shades;
};
uint32_t shade_of(uint32_t want, uint32_t part_base, uint32_t shade_base);  // `want` darkened as the shade is
struct MaskPixels { uint32_t width = 0, height = 0; std::vector<uint8_t> on; };  // on: nonzero, the part
MaskPixels mask_of(uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba);
Labels label(const link_masks::RawTexture& t, const Texture& what, const std::vector<MaskPixels>& masks);
// what tint_labels() moves for a look: by the model's masks, or (parts null) by the automatic areas of a texture without
// masks (the hair piece, the mouths), from the author's own colour of the area
std::vector<link_masks::Move> moves_of(const Look& look, const Model& m, const Labels* parts, const link_masks::Mask& mask);
std::vector<uint8_t> pack_labels(const std::vector<Labels>& l);
bool unpack_labels(const std::vector<uint8_t>& data, std::vector<Labels>& out);

// my-outfits.json / outfits.json: "colours" the 8 default areas, "models" each model's other parts by its id. The
// models not in play are kept as they were read (Outfit::models). `m` null: no custom model
std::vector<Outfit> parse_outfits(const std::string& text, const char* source, const Model* m);
std::string outfits_text(const std::vector<Outfit>& all, const Model* m);
// one save file's look on a model
std::string look_text(const Look& l, const Model& m, int file);
bool parse_look(const std::string& text, const Model& m, Look& out);

// ---- the port (link_model_port.cpp) ----
// The model of the content mod in use, null for none (read once the game opened its 3D pack). Game thread.
const Model* active();
// Its textures' labels, null until the worker made them (or if they can't be made: a line in the log). Starts it.
const std::vector<Labels>* labels();
bool labels_failed();
// Every logic frame: shows the casual-only pieces in the casual clothes and takes them off in the hero's (in every pass,
// shadows too). worn: 1 casual, 0 the hero's, -1 no Link now (as it was)
void clothes(int worn);
std::array<Look, 3> read_looks(const Model& m);
void save_look(int file, const Look& l);  // the active model's; an empty look removes its file
void clear_looks(int file);               // every model's look of a save file (a new game saved over it)
}  // namespace link_model
