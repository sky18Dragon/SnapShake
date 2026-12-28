// Real downloader and album implementation, scripted HTTP, temporary disk.
// Synthetic JPEG marker stream for container/transfer tests, not image decoding.
#include "http_stubs.h"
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

static std::vector<uint8_t> original(12 * 1024 * 1024 + 31, 0x31);
static size_t offset;
static int opened;
static bool isOpen, cancel;
static int64_t clockUs;
static enum { normal, chunked, lost, truncated, redirect, overLimit, stop, timeout } mode;

int64_t esp_timer_get_time() { return clockUs; }
void *esp_http_client_init(esp_http_client_config_t *c) {
    assert(!isOpen && !strcmp(c->host, "192.168.0.1") && c->port == 80);
    assert(c->disable_auto_redirect && !strcmp(c->path, "/v1/photos/100GR/P%2001.JPG"));
    offset = 0;
    ++opened;
    return &offset;
}
int esp_http_client_open(void *, int n) { assert(!n); isOpen = true; return ESP_OK; }
int64_t esp_http_client_fetch_headers(void *) {
    if (mode == overLimit) return 128 * 1024 * 1024;
    if (mode == chunked) return 0;
    return original.size() + (mode == truncated ? 1 : 0);
}
int esp_http_client_get_status_code(void *) { return mode == redirect ? 302 : 200; }
int esp_http_client_read(void *, char *dst, int n) {
    assert(n <= 8192 && isOpen);
    if (offset && mode == lost) return -1;
    if (offset && mode == stop) cancel = true;
    if (mode == timeout) clockUs += 91000000;
    size_t count = std::min(size_t(n), original.size() - offset);
    memcpy(dst, original.data() + offset, count);
    offset += count;
    return int(count);
}
bool esp_http_client_is_complete_data_received(void *) { return offset == original.size() && mode != truncated; }
void esp_http_client_close(void *) { isOpen = false; }
void esp_http_client_cleanup(void *) { assert(!isOpen); --opened; }
static bool cancelled() { return cancel; }

int main() {
    const uint8_t prefix[] = {0xff,0xd8, 0xff,0xe1,0,6,0xff,0xd8,0xff,0xd9,
                              0xff,0xc0,0,11,8,0x0f,0xa0,0x17,0x70,1,1,17,0};
    memcpy(original.data(), prefix, sizeof(prefix));
    original[original.size()-2] = 0xff;
    original.back() = 0xd9;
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
        bool ok = album_store(".", &p, cancelled, &pos);
        assert(!opened);
        return ok;
    };
    auto step = [&](album_pos_t pos, bool next) {
        return album_step(".", pos, next, buf.data(), &read, &sel);
    };
    assert(step({}, false) == ALBUM_END);
    for (auto failure : {lost, truncated, redirect, overLimit, stop, timeout}) {
        mode = failure;
        cancel = false;
        assert(!save(a) && fs::is_empty("SNAPSHAK"));
    }
    mode = normal;
    original.back() = 0;
    assert(!save(a));
    original.back() = 0xd9;
    original[15] = 1;
    original[17] = 1;
    assert(!save(a)); // preview masquerading as original
    memcpy(original.data(), prefix, sizeof(prefix));
    assert(save(a) && a.id == 1);
    std::ifstream disk("SNAPSHAK/00000001.JPG", std::ios::binary);
    std::vector<uint8_t> bytes(original.size());
    disk.read(reinterpret_cast<char *>(bytes.data()), bytes.size());
    assert(bytes == original && disk.peek() == EOF);
    assert(step(a, true) == ALBUM_END && step(a, false) == ALBUM_END);
    std::ofstream("SNAPSHAK/00000002.TMP") << "old";
    std::ofstream("SNAPSHAK/00000003.JPG") << "orphan";
    preview[2] = 2;
    mode = chunked;
    assert(save(b) && b.id == 4);
    preview[2] = 3;
    assert(save(c) && c.id == 5);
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
    fs::resize_file("SNAPSHAK/00000004.SNP", 100);
    assert(step(c, false) == ALBUM_OK && sel.id == 1);
    assert(step(a, true) == ALBUM_OK && sel.id == 5);
    fs::remove("SNAPSHAK/00000005.JPG");
    assert(step(a, true) == ALBUM_ERROR);
    assert(fs::file_size("SNAPSHAK/00000002.TMP") == 3);
    assert(fs::file_size("SNAPSHAK/00000003.JPG") == 6);
    std::cout << "album streaming, failures, checksum, ordering and metadata PASSED\n";
}
