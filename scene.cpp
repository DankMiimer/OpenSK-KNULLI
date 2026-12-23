// A field of survey markers in synthetic cells. No commercial input required.
#include "app_test_paks.h"
#include <stdexcept>

static void require(bool ok) {
    if (!ok) throw std::runtime_error("Failed to create synthetic data");
}

static void marker(osk::PakWriter &out, u64 key) {
    auto blob = make_mesh({TestMaterial{}}, 0, 180);
    OskMeshHeader h;
    memcpy(&h, blob.data(), sizeof h);
    // A square base and a tip. Coordinates are quantized in object space.
    const s16 points[][3] = {{-9500,-9500,0}, {9500,-9500,0}, {9500,9500,0},
                              {-9500,9500,0}, {0,0,32000}};
    const u16 corners[] = {0,1,4, 1,2,4, 2,3,4, 3,0,4, 0,2,1, 0,3,2};
    h.vertex_count = 5;
    h.index_count = 18;
    blob.resize(h.vertex_offset);
    for (const auto &p : points) {
        auto offset = blob.size();
        blob.resize(offset + h.vertex_stride);
        memcpy(blob.data() + offset, p, sizeof p);
    }
    pad16(blob);
    h.index_offset = blob.size();
    push(blob, corners, sizeof corners);
    pad16(blob);
    OskSubmesh part{};
    part.vertex_count = h.vertex_count;
    part.index_count = h.index_count;
    part.sphere[3] = 180;
    memcpy(blob.data() + h.submesh_offset, &part, sizeof part);
    memcpy(blob.data(), &h, sizeof h);
    require(out.add(key, OSK_ASSET_MESH, blob.data(), blob.size()));
}

static std::vector<u8> tile(int x, int y) {
    auto bytes = flat_terrain(x,y);
    OskTerrainHeader header;
    memcpy(&header, bytes.data(), sizeof header);
    header.index_offset = bytes.size();
    for (int row = 0; row < 16; ++row) {
        for (int col = 0; col < 16; ++col) {
            int a = row * 17 + col;
            for (u16 index : {a,a+1,a+17, a+17,a+1,a+18})
                push(bytes, &index, sizeof index);
        }
    }
    header.index_count = (bytes.size() - header.index_offset) / sizeof(u16);
    memcpy(bytes.data(), &header, sizeof header);
    return bytes;
}

int main(int argc, char **argv) {
    if (argc != 2 || mkdir(argv[1], 0700)) {
        fprintf(stderr, "Pass a NEW directory to make-scene. Existing paths refused.\n");
        return 2;
    }
    std::string root = std::string(argv[1]) + "/";
    osk::PakWriter props, map;
    const u64 id = osk_path_key("probe/survey-marker");
    require(props.open(root + "meshes.osk"));
    marker(props, id);
    require(props.finish());
    require(map.open(root + "world_tamriel.osk"));
    constexpr int side = 5;
    OskWorldHeader meta{};
    meta.magic = OSK_WORLD_MAGIC;
    meta.version = OSK_WORLD_VERSION;
    meta.world_form_id = WORLD;
    strcpy(meta.editor_id, "Survey");
    meta.max_x = meta.max_y = side-1;
    meta.cell_count = side * side;
    std::vector<u8> table(sizeof meta);
    pad16(table);
    meta.cell_offset = table.size();
    for (int row = 0; row < side; ++row) {
        for (int col = 0; col < side; ++col) {
            OskWorldCellEntry entry{};
            entry.grid_x = col;
            entry.grid_y = row;
            entry.z_min = -10;
            entry.z_max = 200;
            entry.flags = OSK_CELLF_EXTERIOR | OSK_CELLF_HAS_TERRAIN;
            push(table, &entry, sizeof entry);
            auto ground = tile(col,row);
            auto key = [=](u32 type){ return osk_synth_key(type,WORLD,col,row); };
            auto land = key(OSK_ASSET_TERRAIN);
            require(map.add(land, OSK_ASSET_TERRAIN, ground.data(), ground.size()));
            std::vector<TestRef> markers;
            for (int i=0; i<64; ++i) {
                float x = OSK_CELL_SIZE * col + (i % 8 + 0.5f) * 512;
                float y = OSK_CELL_SIZE * row + (i / 8 + 0.5f) * 512;
                markers.push_back({id,x,y,0,180});
            }
            auto cell = make_cell(WORLD,col,row,markers,land);
            require(map.add(key(OSK_ASSET_CELL), OSK_ASSET_CELL, cell.data(), cell.size()));
        }
    }
    pad16(table);
    meta.lod_offset = table.size();
    memcpy(table.data(), &meta, sizeof meta);
    require(map.add(osk_synth_key(OSK_ASSET_WORLD,WORLD,0,0), OSK_ASSET_WORLD, table.data(), table.size()));
    require(map.finish());
    return 0;
}
