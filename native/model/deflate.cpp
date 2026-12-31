// Fortuan song model (task NUI stage 2, T4): raw deflate, inflate and CRC-32 through miniz (native/third_party/miniz, MIT).
#include "zip.h"
#include "../third_party/miniz/miniz.h"
#include <algorithm>
#include <cstdlib>

namespace fm {
namespace zip {

uint32_t crc32(const void* p, size_t n, uint32_t crc) { return (uint32_t)mz_crc32(crc, (const unsigned char*)p, n); }

bool deflateRaw(std::string_view in, std::string& out, int level) {
    size_t n = 0;
    mz_uint flags = tdefl_create_comp_flags_from_zip_params(level, -15, 0);   // negative window bits: raw deflate, no zlib header
    void* p = tdefl_compress_mem_to_heap(in.data(), in.size(), &n, (int)flags);
    if (!p && !in.empty()) return false;
    if (!p) { out.assign("\x03\x00", 2); return true; }               // an empty input: one empty final block
    out.assign((const char*)p, n);
    mz_free(p);
    return true;
}

bool inflateRaw(std::string_view in, size_t expect, std::string& out) {
    if (expect > in.size() * 1032 + 64) { out.clear(); return false; }   // so little input never holds that much: a damaged size
    if (expect == 0) { out.clear(); char one; return in.empty() || tinfl_decompress_mem_to_mem(&one, 1, in.data(), in.size(), 0) == 0; }
    out.resize(expect);
    size_t got = tinfl_decompress_mem_to_mem(&out[0], expect, in.data(), in.size(), 0);
    return got == expect;
}

// The size is not known before. The room grows as it fills, up to maxBytes and up to what so much input can hold at the very
// most (1032 for 1): miniz goes on for ever over some damaged data, making zeros out of an input that has ended.
bool inflateRawAny(std::string_view in, size_t maxBytes, std::string& out) {
    const size_t most = std::min(maxBytes, in.size() > (size_t)-1 / 1100 ? maxBytes : in.size() * 1032 + 64);
    tinfl_decompressor d; tinfl_init(&d);
    size_t at = 0, n = 0;
    out.assign(std::min(most, std::max<size_t>(in.size() * 4, 32768)), '\0');
    for (;;) {
        size_t take = in.size() - at, room = out.size() - n;
        const tinfl_status st = tinfl_decompress(&d, (const mz_uint8*)in.data() + at, &take, (mz_uint8*)&out[0], (mz_uint8*)&out[0] + n, &room, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
        at += take; n += room;
        if (st == TINFL_STATUS_DONE) { out.resize(n); return true; }
        if (st != TINFL_STATUS_HAS_MORE_OUTPUT || out.size() >= most) { out.clear(); return false; }
        out.resize(out.size() > most / 2 ? most : out.size() * 2);
    }
}

}  // namespace zip
}  // namespace fm
