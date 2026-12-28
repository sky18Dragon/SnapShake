// Exercise the real album on a temporary filesystem.
extern "C" {
#include "album.h"
}
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
namespace fs = std::filesystem;

int main() {
    uint8_t preview[] = {0xff,0xd8,1,0xff,0xd9};
    camera_link_photo_t p{}, read{};
    strcpy(p.name,"100GR/P 01.JPG");
    p.jpeg = preview;
    p.length = sizeof(preview);
    p.metadata.orientation = 8;
    p.metadata.aspect = SNAP_ASPECT_4_3;
    strcpy(p.metadata.city,"成都");
    strcpy(p.metadata.model,"RICOH GR IV");
    strcpy(p.metadata.exposure,"f/5.6   1/30s   ISO 400");
    album_pos_t a{}, b{}, c{}, sel{};
    std::vector<uint8_t> buf(CAMERA_PREVIEW_MAX);
    auto save = [&](album_pos_t &pos) {
        return album_store(".", &p, &pos);
    };
    auto step = [&](album_pos_t pos, bool next) {
        return album_step(".", pos, next, buf.data(), &read, &sel);
    };
    assert(step({}, false) == ALBUM_END);
    p.length = 0;
    assert(!save(a));
    p.length = CAMERA_PREVIEW_MAX + 1;
    assert(!save(a));
    p.length = sizeof(preview);
    assert(!album_store("missing/subdir", &p, &a));
    // Fixed legacy SNP1 fixture with a five-byte embedded preview and a
    // separate, larger JPG. Its old cursor must remain valid after upgrade.
    fs::create_directory("SNAPSHAK");
    std::ofstream("SNAPSHAK/00000001.JPG", std::ios::binary) << "original";
    uint8_t old[148] = {'S','N','P','1',8,uint8_t(p.metadata.aspect),0,0,8,0,0,0,5};
    memcpy(old+20, p.metadata.city, 32);
    memcpy(old+52, p.metadata.model, 40);
    memcpy(old+92, p.metadata.exposure, 56);
    uint32_t hash = 2166136261u;
    for (size_t i=0; i<sizeof(old); i++)
        if (i<16 || i>=20) hash = (hash ^ old[i])*16777619u;
    for (auto v : preview) hash = (hash ^ v)*16777619u;
    for (int i=0; i<4; i++) old[16+i] = uint8_t(hash >> (8*i));
    {
        std::ofstream disk("SNAPSHAK/00000001.SNP", std::ios::binary);
        disk.write(reinterpret_cast<const char *>(old), sizeof(old));
        disk.write(reinterpret_cast<const char *>(preview), sizeof(preview));
    }
    a = {1, hash};
    assert(step({}, true) == ALBUM_OK && sel.id == 1 && sel.tag == hash);
    assert(step(a, false) == ALBUM_END);
    std::ofstream("SNAPSHAK/00000002.TMP") << "old";
    std::ofstream("SNAPSHAK/00000003.JPG") << "orphan";
    preview[2] = 2;
    assert(save(b) && b.id == 4);
    assert(fs::file_size("SNAPSHAK/00000004.SNP") == sizeof(old));
    std::ifstream disk("SNAPSHAK/00000004.JPG", std::ios::binary);
    uint8_t bytes[sizeof(preview)];
    disk.read(reinterpret_cast<char *>(bytes), sizeof(bytes));
    assert(disk && disk.peek() == EOF && !memcmp(bytes, preview, sizeof(bytes)));
    assert(step(b, true) == ALBUM_END);
    preview[2] = 3;
    assert(save(c) && c.id == 5);
    assert(album_current(".", a, buf.data(), &read) && read.jpeg[2] == 1);
    assert(album_current(".", b, buf.data(), &read) && read.jpeg[2] == 2);
    assert(!album_current(".", {b.id, b.tag ^ 1u}, buf.data(), &read));
    assert(!album_current(".", {}, buf.data(), &read));
    assert(!album_current(".", {99, a.tag}, buf.data(), &read));
    assert(step({}, false) == ALBUM_OK && sel.id == 5);
    assert(step(c, false) == ALBUM_OK && sel.id == 4 && read.jpeg[2] == 2);
    assert(step(b, false) == ALBUM_OK && sel.id == 1 && read.jpeg[2] == 1);
    assert(!strcmp(read.metadata.city,"成都") && !strcmp(read.metadata.model,p.metadata.model));
    assert(!strcmp(read.metadata.exposure,p.metadata.exposure) && read.metadata.orientation == 8);
    assert(read.metadata.aspect == SNAP_ASPECT_4_3);
    assert(step(a, true) == ALBUM_OK && sel.id == 4);
    assert(step(c, true) == ALBUM_END);
    a.tag ^= 1; // swapped card
    assert(step(a, false) == ALBUM_OK && sel.id == 5);
    a.tag ^= 1;
    {
        std::fstream bad("SNAPSHAK/00000004.SNP", std::ios::in | std::ios::out | std::ios::binary);
        bad.seekp(-3, std::ios::end);
        bad.put(9);
        assert(bad.good());
    }
    assert(step(c, false) == ALBUM_OK && sel.id == 1);
    // Restore metadata, then corrupt a JPG without changing its length.
    {
        std::fstream hdr("SNAPSHAK/00000004.SNP", std::ios::in | std::ios::out | std::ios::binary);
        hdr.seekp(-3, std::ios::end);
        hdr.put(0);
    }
    assert(step(c, false) == ALBUM_OK && sel.id == 4);
    {
        std::fstream jpg("SNAPSHAK/00000004.JPG", std::ios::in | std::ios::out | std::ios::binary);
        jpg.put(0);
    }
    assert(step(c, false) == ALBUM_OK && sel.id == 1);
    assert(!album_current(".", b, buf.data(), &read));
    fs::resize_file("SNAPSHAK/00000004.SNP", 100);
    assert(step(c, false) == ALBUM_OK && sel.id == 1);
    assert(step(a, true) == ALBUM_OK && sel.id == 5);
    fs::remove("SNAPSHAK/00000005.JPG");
    assert(step(a, true) == ALBUM_ERROR);
    assert(fs::file_size("SNAPSHAK/00000002.TMP") == 3);
    assert(fs::file_size("SNAPSHAK/00000003.JPG") == 6);
    std::cout << "album preview, legacy pairs, failures, checksum, ordering and metadata PASSED\n";
}
