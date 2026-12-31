// SPDX-License-Identifier: MPL-2.0
//
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this
// file, You can obtain one at https://mozilla.org/MPL/2.0/.

// File and console I/O, $monitor and $strobe, $readmem, plusargs, $system and DPI helpers.

#include "Format.h"
#include "NumberText.h"
#include "RuntimeInternal.h"
#include "Sequence.h"

using namespace rt_internal;

namespace rt_internal {

std::array<Stream, 31>   mcd_channels;
std::vector<Stream>      fd_streams;
MonitorState             g_monitor;
std::vector<void*>       g_strobe_queue;
std::vector<std::string> g_plusargs;

} // namespace rt_internal

namespace {

// -- File I/O descriptor tables (LRM §21.3) --
//
// Two integer descriptor kinds share this state, distinguished by bit 31 (see
// Runtime.h). The tables are process-global and unsynchronized: one simulator
// per process, single-threaded. Adding thread safety later means a lock around
// these two containers plus stdio's own per-stream locking on the writes.

// Bit 31: set marks an FD, clear marks an MCD.
constexpr int32_t kFdBit = static_cast<int32_t>(0x80000000u);

// A filename / source ASCII argument, from either representation. A dynamic
// string (`forward` != 0) is already natural byte order and exact length; a
// packed-ASCII vector is little-endian (byte 0 = last char) and reverses via
// unpack_ascii. Mirrors the $readmem / $dumpfile split (rt_readmem / vcd_open).
std::string read_ascii_arg(const char* buf, uint32_t len, int32_t forward) {
    return forward != 0 ? std::string(buf, len) : unpack_ascii(buf, len);
}

// Like read_ascii_arg, but drops every NUL byte from a packed-ASCII vector
// (LRM 6.16: converting to string removes "\0").
std::string read_string_arg(const char* buf, uint32_t len, int32_t forward) {
    return forward != 0 ? std::string(buf, len) : unpack_string(buf, len);
}

// Apply `op(stream, index)` to every open stream `desc` names (LRM 21.3.1): with bit
// 31 set the one FD of that index, else the channel of each set bit.
template<typename Op>
void for_each_stream(int32_t desc, Op op) {
    if ((desc & kFdBit) != 0) {
        const uint32_t idx = static_cast<uint32_t>(desc & ~kFdBit);
        if (idx < fd_streams.size() && fd_streams[idx].file != nullptr) {
            op(fd_streams[idx], idx);
        }
        return;
    }
    for (uint32_t b = 0; b < 31; ++b) {
        if ((desc & (int32_t{ 1 } << b)) != 0 && mcd_channels[b].file != nullptr) {
            op(mcd_channels[b], b);
        }
    }
}

// The stream of an FD, or nullptr if `desc` names no open one. A descriptor with bit
// 31 clear is not an FD, so the 0 a failed $fopen returns does not name stdin.
Stream* fd_stream(int32_t desc) {
    Stream* stream = nullptr;
    if ((desc & kFdBit) != 0) {
        for_each_stream(desc, [&](Stream& s, uint32_t) { stream = &s; });
    }
    return stream;
}

// -- The error of each operation (LRM 21.3.7) --
//
// "A string description of the type of error encountered by the most recent file
// I/O operation": $ferror takes a descriptor, so the most recent operation is read
// per descriptor. Every operation records its outcome, an errno value or 0, in the
// streams it works on; descriptor 0 has its own, and a write to it selects no file
// and records nothing. A closed FD has nowhere to record. Reaching end of file is
// no error, and $feof and $ferror are queries, not operations.

// The error $ferror reports for `desc` (for an MCD, the first among its open
// channels), or -1 for a descriptor that names nothing open.
int last_error(int32_t desc) {
    if (desc == 0) {
        return zero_fd_error;
    }
    int code = -1;
    for_each_stream(desc, [&](const Stream& s, uint32_t) {
        if (code <= 0) {
            code = s.error;
        }
    });
    return code;
}

// The stream a read or positioning operation on `fd` works on. An MCD or 0 names
// none: null, after recording that failure.
Stream* op_stream(int32_t fd) {
    if ((fd & kFdBit) != 0) {
        return fd_stream(fd);
    }
    if (fd == 0) {
        zero_fd_error = EBADF;
    } else {
        for_each_stream(fd, [](Stream& s, uint32_t) { s.record(EBADF); });
    }
    return nullptr;
}

// One read operation on `fd`, `read(stream)`, with its outcome recorded; `none` when `fd`
// names no stream. A failed read sets errno, so one that leaves it 0 needs no look at
// the stream, which is a locked call.
template<typename T, typename Read>
T read_op(int32_t fd, T none, Read read) {
    Stream* const s = op_stream(fd);
    if (s == nullptr) {
        return none;
    }
    // Recorded here because a C library need not set errno for a read of a write-only
    // stream: the Windows one sets only the stream's error indicator.
    if (!s->readable) {
        s->record(EBADF);
        return none;
    }
    // Drop the indicator an earlier operation left, but not the end of file $feof
    // reports; a stream at its end reads nothing and leaves errno 0.
    if (s->stale && std::feof(s->file) == 0) {
        std::clearerr(s->file);
        s->stale = false;
    }
    errno            = 0;
    const T   result = read(*s);
    const int code   = errno;
    // Reads that stopped at end of file did not fail.
    const bool failed = code != 0 && std::ferror(s->file) != 0 && std::feof(s->file) == 0;
    s->record(failed ? code : 0);
    return result;
}

// Store `count` bytes right-justified into a packed vector's planes: byte 0 (LSB)
// holds the last byte, higher bytes precede it, the top bytes are cleared. When
// the bytes overflow the vector the low (rightmost) `capacity` are kept. must ==
// may (bytes are fully known) and the z plane is cleared. width % 8 == 0 (the
// backend guards it), so the must / may plane halves stay byte-aligned. A narrow
// 2-state slot holds only the iW value word, so exactly `capacity` bytes are
// written (a wider write would overrun into the adjacent state field). Shared by
// $fgets, $sformat / $swrite, and $ferror.
void store_string_planes(uint8_t* mm, uint8_t* z, uint32_t width, const uint8_t* bytes, uint32_t count,
                         bool narrow) {
    const uint32_t capacity = width / 8;
    std::memset(mm, 0, narrow ? capacity : static_cast<size_t>(capacity) * 2);
    if (z != nullptr) { // null when the target's slot has no z word (z elision)
        std::memset(z, 0, capacity);
    }
    const uint32_t keep = count < capacity ? count : capacity;
    for (uint32_t k = 0; k < keep; ++k) {
        const uint8_t byte = bytes[count - 1 - k]; // last byte read lands in mm[0]
        mm[k]              = byte;                 // must half (low `width` bits)
        if (!narrow) {
            mm[capacity + k] = byte; // may half (high `width` bits)
        }
    }
}

// Write a ≤64-bit value's planes into a packed vector: the must|may word (must in
// the low `width` bits, may above) at `mm`, plus the z word at `z`. Values are
// masked to `width`. A narrow 2-state slot stores only the iW must word (x/z bits
// are 0 there by construction, LRM 6.3.1). Shared by $readmem, $fread, and the
// $fscanf / $sscanf engine.
void write_word_planes(uint8_t* mm, uint8_t* z, uint32_t width, uint64_t must, uint64_t may, uint64_t zz,
                       bool narrow) {
    const uint64_t wmask = width >= 64 ? ~uint64_t{ 0 } : ((uint64_t{ 1 } << width) - 1);
    must &= wmask;
    if (narrow) {
        std::memcpy(mm, &must, (width + 7) / 8);
        return;
    }
    may &= wmask;
    zz &= wmask;
    const unsigned __int128 mmv = static_cast<unsigned __int128>(must) |
                                  (static_cast<unsigned __int128>(may) << width);
    std::memcpy(mm, &mmv, (2 * width + 7) / 8);
    // A slot without a z word was proved never-z (z elision); a z bit written into
    // it would be dropped, so it means the may-z analysis missed this writer.
    assert((z != nullptr || zz == 0) && "a z bit written to a slot the may-z analysis proved never-z");
    if (z != nullptr) { // null when the target's slot has no z word (z elision)
        std::memcpy(z, &zz, (width + 7) / 8);
    }
}

// -- Wide (> 64-bit) plane assembly for $readmem / $fread --
//
// The <= 64-bit path above packs into one __int128; a wider element assembles
// its value in a little-endian word array (ceil(width/64) words) instead. These
// helpers are the multi-word analogues of the `(v << k) | d` accumulation and
// the `must | (may << width)` packing the scalar path does in machine words.
// (plane_words is defined above with the display formatting helpers.)

// Mask the top word of a `words`-word little-endian value to `width` bits.
void mask_top(uint64_t* a, uint32_t words, uint32_t width) {
    const uint32_t bits = width % 64;
    if (bits != 0) {
        a[words - 1] &= (uint64_t{ 1 } << bits) - 1;
    }
}

// Shift the `words`-word value left by `shift` bits, in place (high bits drop).
void wide_shl(uint64_t* a, uint32_t words, uint32_t shift) {
    if (shift == 0) {
        return;
    }
    const uint32_t ws = shift / 64;
    const uint32_t bs = shift % 64;
    for (int32_t k = static_cast<int32_t>(words) - 1; k >= 0; --k) {
        uint64_t v = 0;
        if (static_cast<uint32_t>(k) >= ws) {
            v = a[k - ws] << bs;
            if (bs != 0 && static_cast<uint32_t>(k) > ws) {
                v |= a[k - ws - 1] >> (64 - bs);
            }
        }
        a[k] = v;
    }
}

// OR `src` (`words` words) shifted left by `shift` bits into `dst`, which must
// have room for the shifted result. Used to lay `may` above `must` in the packed
// must|may vector.
void wide_or_shifted(uint64_t* dst, const uint64_t* src, uint32_t words, uint32_t shift) {
    const uint32_t ws = shift / 64;
    const uint32_t bs = shift % 64;
    for (uint32_t k = 0; k < words; ++k) {
        dst[ws + k] |= src[k] << bs;
        if (bs != 0) {
            dst[ws + k + 1] |= src[k] >> (64 - bs);
        }
    }
}

// The string a numeric conversion into a `string` stores: the converted value cast
// to string (LRM 6.16), sized like an unsized literal (LRM 5.7.1: at least 32 bits,
// signed for a decimal, wider when its digits need it; docs/LRM_NOTES.md). `must`
// is the value plane over `words` words, already negated for a negative decimal,
// with a free top bit above the magnitude; unknown digits are 0 in it. A decimal
// is as wide as its two's complement needs, a based value as its digits (`digit_width`
// bits). The cast zero-fills to whole bytes, writes them most significant first and
// drops every 0 byte ("\0" never belongs to a string).
std::string numeric_to_string(const uint64_t* must, uint32_t words, bool decimal, uint32_t digit_width) {
    uint32_t width = digit_width;
    if (decimal) {
        const bool negative = (must[words - 1] >> 63) != 0;
        uint32_t   bits     = 0;
        for (uint32_t k = words; k-- > 0 && bits == 0;) {
            const uint64_t w = negative ? ~must[k] : must[k];
            if (w != 0) {
                bits = k * 64 + 64 - static_cast<uint32_t>(__builtin_clzll(w));
            }
        }
        width = bits + 1;
    }
    width                  = std::max<uint32_t>(width, 32);
    const uint32_t nbytes = (width + 7) / 8;
    std::string    out;
    for (uint32_t j = nbytes; j-- > 0;) {
        auto byte = static_cast<uint8_t>(must[j / 8] >> (8 * (j % 8)));
        if (j == nbytes - 1 && width % 8 != 0) {
            byte = static_cast<uint8_t>(byte & ((1u << (width % 8)) - 1));
        }
        if (byte != 0) {
            out.push_back(static_cast<char>(byte));
        }
    }
    return out;
}

// Wide sibling of write_word_planes: the value planes are little-endian word
// arrays (`words` = plane_words(width)). Masks each to `width`, then writes the
// packed must|may vector (must low, may above) and the z word, matching the
// scalar layout bit for bit.
void write_word_planes_wide(uint8_t* mm, uint8_t* z, uint32_t width, uint64_t* must, uint64_t* may, uint64_t* zz,
                            bool narrow) {
    const uint32_t words = plane_words(width);
    mask_top(must, words, width);
    if (narrow) {
        std::memcpy(mm, must, (width + 7) / 8);
        return;
    }
    mask_top(may, words, width);
    // packed holds 2*width bits; +1 word of slack for a shift straddling the top.
    std::vector<uint64_t> packed((2 * width + 63) / 64 + 1, 0);
    std::memcpy(packed.data(), must, words * sizeof(uint64_t));
    wide_or_shifted(packed.data(), may, words, width);
    std::memcpy(mm, packed.data(), (2 * width + 7) / 8);
    if (z != nullptr) { // null when the target's slot has no z word (z elision)
        mask_top(zz, words, width);
        std::memcpy(z, zz, (width + 7) / 8);
    } else {
        // As in write_word_planes: a z bit here means the may-z analysis missed
        // this writer.
        mask_top(zz, words, width);
        assert(std::all_of(zz, zz + words, [](uint64_t w) { return w == 0; }) &&
               "a z bit written to a slot the may-z analysis proved never-z");
    }
}

// Write already-rendered bytes to a descriptor: an FD's stream, or every set
// channel of an MCD (LRM §21.3.4).
void write_raw(int32_t desc, const std::string& out) {
    for_each_stream(desc, [&](Stream& s, uint32_t) { s.record(s.write(out)); });
}

} // namespace

extern "C" void rt_fwrite(int32_t desc, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_arg* argv) {
    io_ensure_init();
    // Write raw: `out` may contain '%' or '{}' that printf/std::print would treat
    // as format syntax.
    std::string out;
    render(out, { fmt, fmt_len }, argc, argv);
    write_raw(desc, out);
}

extern "C" void rt_monitor_set(void* ramp, void* record) {
    g_monitor.ramp   = ramp;
    g_monitor.record = record;
    g_monitor.has    = true;
    g_monitor.primed = false; // print at the first settled instant
    g_monitor.last.clear();
}

// The monitor flag is one for the whole simulation (LRM 21.2.3): a new $monitor
// does not change it, and $monitoroff before the first $monitor still turns it off.
extern "C" void rt_monitor_off() {
    g_monitor.enabled = false;
}

// $monitoron turns the flag on and, when a list is set up, returns its body for
// the caller to run at once, so the display is immediate (LRM 21.2.3). A call
// that turns the flag on from off also makes that display the baseline of the
// end-of-step check, so the values are not displayed again in the same step.
extern "C" void* rt_monitor_on() {
    g_monitor.rebase  = !g_monitor.enabled;
    g_monitor.enabled = true;
    if (!g_monitor.has) {
        return nullptr;
    }
    g_monitor.immediate = true;
    return g_monitor.ramp;
}

extern "C" void* rt_monitor_active_ramp() {
    return (g_monitor.has && g_monitor.enabled) ? g_monitor.ramp : nullptr;
}

extern "C" void* rt_monitor_active_record() {
    return g_monitor.record;
}

namespace {

// rt_arg flags bit 3: an argument a monitor does not compare.
constexpr uint32_t kArgUnwatched = 8;

// The bytes that identify the values of every argument a monitor compares, in
// argument order: what $monitor compares from one time step to the next. A value
// is its planes (a real its bit pattern, a string its characters), so two values
// that print alike but differ, such as a %c of a vector whose high bits changed,
// differ here too.
std::string monitor_key_image(uint32_t argc, const rt_arg* argv) {
    std::string key;
    for (uint32_t k = 0; k < argc; ++k) {
        const rt_arg& a = argv[k];
        if ((a.flags & kArgUnwatched) != 0) {
            continue;
        }
        if ((a.flags & 2u) != 0) {
            const auto*    s   = reinterpret_cast<const rt_string*>(a.val);
            const uint64_t len = str_len(s);
            key.append(reinterpret_cast<const char*>(&len), sizeof len);
            key.append(str_data(s), len);
        } else if ((a.flags & 4u) != 0) {
            key.append(reinterpret_cast<const char*>(a.val), sizeof(uint64_t));
        } else {
            const size_t bytes = size_t{ plane_words(a.width) } * sizeof(uint64_t);
            key.append(reinterpret_cast<const char*>(a.val), bytes);
            key.append(reinterpret_cast<const char*>(a.xz), bytes);
            key.append(reinterpret_cast<const char*>(a.z), bytes);
        }
    }
    return key;
}

} // namespace

// $monitor's print (LRM 21.2.2): a monitor prints when an argument other than
// $time, $stime or $realtime changes value, and once when it is armed (`primed`).
// Change is a change of value, not of rendered text. The display of $monitoron
// (`immediate`) prints whatever the values are.
extern "C" void rt_monitor_emit(int32_t desc, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_arg* argv) {
    io_ensure_init();
    std::string key = monitor_key_image(argc, argv);
    if (std::exchange(g_monitor.immediate, false)) {
        if (g_monitor.rebase) {
            g_monitor.primed = true;
            g_monitor.last   = std::move(key);
        }
    } else {
        if (g_monitor.primed && key == g_monitor.last) {
            return;
        }
        g_monitor.primed = true;
        g_monitor.last   = std::move(key);
    }
    std::string out;
    render(out, { fmt, fmt_len }, argc, argv);
    write_raw(desc, out);
}

extern "C" void rt_strobe_pend(void* handle) {
    g_strobe_queue.push_back(handle);
}

extern "C" void* rt_strobe_pop() {
    if (g_strobe_read >= g_strobe_queue.size()) {
        g_strobe_queue.clear();
        g_strobe_read = 0;
        return nullptr;
    }
    return g_strobe_queue[g_strobe_read++];
}

extern "C" int32_t rt_fopen_mcd(const char* name_buf, uint32_t name_len, int32_t name_fwd) {
    io_ensure_init();
    const std::string path = read_string_arg(name_buf, name_len, name_fwd);
    // Claim the lowest free channel; bit 0 is the reserved standard output.
    for (int b = 1; b < 31; ++b) {
        if (mcd_channels[b].file == nullptr) {
            std::FILE* f = std::fopen(path.c_str(), "wb");
            if (f == nullptr) {
                zero_fd_error = errno;
                return 0;
            }
            mcd_channels[b] = { f };
            zero_fd_error   = 0;
            return int32_t{ 1 } << b;
        }
    }
    zero_fd_error = EMFILE; // all 30 channels in use
    return 0;
}

extern "C" int32_t rt_fopen_fd(const char* name_buf, uint32_t name_len, int32_t name_fwd,
                               const char* mode_buf, uint32_t mode_len, int32_t mode_fwd) {
    io_ensure_init();
    const std::string path = read_string_arg(name_buf, name_len, name_fwd);
    std::string mode = read_string_arg(mode_buf, mode_len, mode_fwd);
    // Always binary. SystemVerilog file I/O is byte-oriented -- $fwrite emits the
    // bytes the format produced -- so a host that rewrites \n as \r\n on the way
    // out (Windows text mode) would make a design's output platform-dependent,
    // and $fgetc/$fread would see bytes the file does not contain. The VCD writer
    // and $readmem already open binary; this makes $fopen agree. A no-op on
    // POSIX, where the two modes are identical.
    if (mode.find('b') == std::string::npos) {
        mode += 'b';
    }
    std::FILE* f = std::fopen(path.c_str(), mode.c_str());
    if (f == nullptr) {
        zero_fd_error = errno;
        return 0;
    }
    zero_fd_error = 0;
    // As the C library reads a type: by its first letter, and "+" for update.
    const bool   update = mode.find('+') != std::string::npos;
    const bool   append = mode.front() == 'a';
    const Stream stream{ .file     = f,
                         .readable = update || mode.front() == 'r',
                         .writable = update || mode.front() != 'r',
                         .append   = append };
    // LRM Table 21-6 opens for append "at EOF"; C libraries differ in where they start.
    if (append) {
        std::fseek(f, 0, SEEK_END);
    }
    // Reuse a slot emptied by $fclose before growing the table; indices 0..2 are
    // the reserved standard streams.
    uint32_t idx = 3;
    while (idx < fd_streams.size() && fd_streams[idx].file != nullptr) {
        ++idx;
    }
    if (idx == fd_streams.size()) {
        fd_streams.push_back(stream);
    } else {
        fd_streams[idx] = stream;
    }
    return kFdBit | static_cast<int32_t>(idx);
}

extern "C" void rt_fclose(int32_t desc) {
    io_ensure_init();
    // The preopened streams stay open: FDs 0 to 2 and channel 0.
    const uint32_t first = (desc & kFdBit) != 0 ? 3 : 1;
    for_each_stream(desc, [&](Stream& s, uint32_t idx) {
        if (idx >= first) {
            std::fclose(s.file);
            s.file = nullptr;
        }
    });
}

// The $system access tier, set by rt_run before the design runs (0 = off,
// 1 = const, 2 = full). Default off so a design that somehow reaches rt_system
// without rt_run having enabled it is refused, not run.
int g_system_access = 0;

extern "C" int32_t rt_system(const char* cmd_buf, uint32_t cmd_len, int32_t cmd_fwd,
                             int32_t has_arg) {
    // Runtime backstop behind the compile-time --allow-system gate. The frontend
    // refuses to emit this call unless the operator opted in, so reaching here
    // with the tier off means the gate was bypassed — abort loudly rather than
    // run a shell command.
    if (g_system_access == 0) {
        format_fatal("$system reached with shell execution disabled (--allow-system)");
    }
    if (has_arg == 0) {
        // No-arg $system(): probe for a shell (system(NULL) -> nonzero if one
        // exists). LRM §20.17.1.
        return std::system(nullptr);
    }
    const std::string cmd = read_string_arg(cmd_buf, cmd_len, cmd_fwd);
    return std::system(cmd.c_str());
}

extern "C" int32_t rt_fgetc(int32_t fd) {
    io_ensure_init();
    return read_op(fd, -1, [](Stream& s) { return s.get(); });
}

extern "C" int32_t rt_ungetc(int32_t c, int32_t fd) {
    io_ensure_init();
    Stream* const s = op_stream(fd);
    if (s == nullptr) {
        return -1;
    }
    if (!s->readable || c == EOF) {
        s->record(s->readable ? EINVAL : EBADF);
        return -1;
    }
    s->unget(c);
    s->record(0);
    return 0;
}

extern "C" int32_t rt_feof(int32_t fd) {
    io_ensure_init();
    const Stream* const s = fd_stream(fd);
    return (s == nullptr || s->eof) ? 1 : 0;
}

extern "C" int32_t rt_ftell(int32_t fd) {
    io_ensure_init();
    Stream* const s = op_stream(fd);
    if (s == nullptr) {
        return -1;
    }
    const long pos = s->tell();
    s->record(pos < 0 ? errno : 0);
    return static_cast<int32_t>(pos);
}

extern "C" int32_t rt_fseek(int32_t fd, int32_t offset, int32_t operation) {
    io_ensure_init();
    Stream* const s = op_stream(fd);
    if (s == nullptr) {
        return -1;
    }
    int whence;
    switch (operation) {
        case 0:
            whence = SEEK_SET;
            break;
        case 1:
            whence = SEEK_CUR;
            break;
        case 2:
            whence = SEEK_END;
            break;
        default:
            s->record(EINVAL);
            return -1;
    }
    const bool failed = !s->seek(offset, whence);
    s->record(failed ? errno : 0);
    // mcd_channels[0] and fd_streams[1] share stdout, so repositioning stdout
    // resets mcd_channels[0]'s cached access state.
    if (!failed && s == &fd_streams[1]) {
        mcd_channels[0].last = Stream::Access::Positioned;
    }
    return failed ? -1 : 0;
}

// LRM 21.3.5: "$rewind is equivalent to $fseek (fd,0,0)".
extern "C" int32_t rt_rewind(int32_t fd) {
    return rt_fseek(fd, 0, 0);
}

extern "C" int32_t rt_fgets(uint8_t* mm, uint8_t* z, uint32_t width, int32_t fd, uint32_t flags) {
    io_ensure_init();
    const uint32_t capacity = width / 8;
    // Read up to `capacity` characters, stopping once a newline is stored (LRM
    // §21.3.4).
    std::vector<uint8_t> line;
    line.reserve(capacity);
    read_op(fd, 0, [&](Stream& s) {
        while (line.size() < capacity) {
            const int c = s.get();
            if (c == EOF) {
                break;
            }
            line.push_back(static_cast<uint8_t>(c));
            if (c == '\n') {
                break;
            }
        }
        return 0;
    });
    const uint32_t count = static_cast<uint32_t>(line.size());
    if (count == 0) {
        return 0;
    }
    store_string_planes(mm, z, width, line.data(), count, (flags & 1u) != 0);
    return static_cast<int32_t>(count);
}

extern "C" void rt_sformat(uint8_t*          mm,
                           uint8_t*          z,
                           uint32_t          width,
                           const char*       fmt,
                           uint32_t          fmt_len,
                           uint32_t          argc,
                           const rt_arg*     argv,
                           uint32_t          flags,
                           const rt_fmt_dyn* dyn) {
    // $sformat / $swrite: render like $display, then store the result into the
    // destination string variable (LRM §21.3.3). An oversized result keeps its low
    // (rightmost) bytes, matching a string-to-narrower-reg assignment.
    std::string out;
    render(out, { fmt, fmt_len }, argc, argv, dyn);
    store_string_planes(mm, z, width, reinterpret_cast<const uint8_t*>(out.data()),
                        static_cast<uint32_t>(out.size()), (flags & 1u) != 0);
}

extern "C" void rt_sformat_str(rt_string*           dst,
                               const char*          fmt,
                               uint32_t             fmt_len,
                               uint32_t             argc,
                               const rt_arg*        argv,
                               const rt_alloc_site* site,
                               const rt_fmt_dyn*    dyn,
                               uint32_t             keep_nul) {
    std::string out;
    render(out, { fmt, fmt_len }, argc, argv, dyn);
    if (keep_nul != 0) {
        rt_string_assign_bytes(dst, out.data(), out.size(), site);
    } else {
        store_string_value(dst, out.data(), out.size(), site);
    }
}

extern "C" int32_t rt_fgets_str(rt_string* dst, int32_t fd, uint32_t limit, const rt_alloc_site* site) {
    io_ensure_init();
    std::string line;
    read_op(fd, 0, [&](Stream& s) {
        while (limit == 0 || line.size() < limit) {
            const int c = s.get();
            if (c == EOF) {
                break;
            }
            line.push_back(static_cast<char>(c));
            if (c == '\n') {
                break;
            }
        }
        return 0;
    });
    const auto count = static_cast<int32_t>(line.size()); // the characters read
    if (count == 0) {
        return 0;
    }
    // A limit is the size of an array of byte, which keeps a NUL; 0 is a string variable.
    if (limit != 0) {
        rt_string_assign_bytes(dst, line.data(), line.size(), site);
    } else {
        store_string_value(dst, line.data(), line.size(), site);
    }
    return count;
}

namespace {

// $ferror's code and message for `desc` (LRM 21.3.7). The codes are errno values.
std::pair<int, const char*> ferror_report(int32_t desc) {
    const int code = last_error(desc);
    if (code < 0) {
        return { -1, "invalid file descriptor" };
    }
    return { code, code == 0 ? "" : std::strerror(code) };
}

} // namespace

extern "C" int32_t rt_ferror(int32_t fd, uint8_t* mm, uint8_t* z, uint32_t width, uint32_t flags) {
    io_ensure_init();
    const auto [code, msg] = ferror_report(fd);
    store_string_planes(mm, z, width, reinterpret_cast<const uint8_t*>(msg),
                        static_cast<uint32_t>(std::strlen(msg)), (flags & 1u) != 0);
    return code;
}

extern "C" int32_t rt_ferror_str(int32_t fd, rt_string* dst, const rt_alloc_site* site) {
    io_ensure_init();
    const auto [code, msg] = ferror_report(fd);
    rt_string_assign_bytes(dst, msg, std::strlen(msg), site);
    return code;
}
namespace {

// A character source for the scan engine: a file ($fscanf) or an in-memory buffer
// ($sscanf), with one character of pushback.
struct ScanSource {
    Stream*        file = nullptr;
    const uint8_t* buf  = nullptr;
    size_t         len  = 0;
    size_t         pos  = 0;

    int get() {
        if (file != nullptr) {
            return file->get();
        }
        return pos < len ? buf[pos++] : EOF;
    }
    void unget(int c) {
        if (c == EOF) {
            return;
        }
        if (file != nullptr) {
            file->unget(c);
        } else if (pos > 0) {
            --pos;
        }
    }
    // A null character is white space for $sscanf alone (LRM 21.3.4.3).
    bool is_ws(int c) const {
        return scan_ws(c) || (c == 0 && file == nullptr);
    }
};

// Skip a run of input whitespace, pushing back the first non-space character.
void skip_ws(ScanSource& src) {
    int c;
    while ((c = src.get()) != EOF && src.is_ws(c)) {
    }
    src.unget(c);
}

// What one conversion read: the planes of an integral value, a real one, or text.
struct ScanField {
    std::vector<uint64_t> must;
    std::vector<uint64_t> may;
    std::vector<uint64_t> z;
    uint32_t              digit_bits = 0; // of a based number, for its size as a string
    double                real       = 0.0;
    bool                  unknown    = false; // the value is 'bx, in the planes too
    std::string           text; // the characters of %s and of a real number

    // `words` is enough for the packed destinations. A number for another destination grows.
    explicit ScanField(uint32_t words) : must(words), may(words), z(words) {}

    void clear() {
        std::fill(must.begin(), must.end(), 0);
        std::fill(may.begin(), may.end(), 0);
        std::fill(z.begin(), z.end(), 0);
        digit_bits = 0;
        real       = 0.0;
        unknown    = false;
        text.clear();
    }
    // The value 'bx: 0 where there is no x (LRM 6.3.1, 6.12.1), and an empty string (LRM 6.16).
    void set_unknown() {
        clear();
        unknown = true;
        std::fill(may.begin(), may.end(), ~uint64_t{ 0 });
    }
    NumberPlanes planes() {
        return { must.data(), may.data(), z.data(), static_cast<uint32_t>(must.size()) };
    }
};

// Reads the number of the conversion `conv` (LRM Table 21-7), at most `maxw` characters unless
// that is 0. False when they are none: a matching failure, or the end of the input when `at_end`.
// The number is for `dest`, null when it is not assigned: a string or a real one keeps every
// digit, however many there are.
bool read_number(ScanSource&        src,
                 char               conv,
                 uint32_t           maxw,
                 const rt_scan_arg* dest,
                 ScanField&         field,
                 bool&              at_end) {
    const auto characters = [&](auto&& take) {
        uint32_t used = 0;
        int      c;
        while ((c = src.get()) != EOF && (maxw == 0 || used < maxw) && take(c)) {
            ++used;
        }
        src.unget(c);
        at_end = used == 0 && c == EOF;
    };
    if (clotho::ScanSpec::is_real(conv)) {
        RealReader number(/*underscores=*/false);
        characters([&](int c) {
            if (!number.take(c)) {
                return false;
            }
            field.text.push_back(static_cast<char>(c));
            return true;
        });
        if (!number.complete()) {
            return false;
        }
        field.real = text_to_real(field.text.data(), field.text.data() + field.text.size());
        return true;
    }
    const bool   whole  = dest != nullptr && (dest->flags & (rt_scan_string | rt_scan_real)) != 0;
    NumberReader number = NumberReader::conversion(conv, field.planes());
    characters([&](int c) {
        if (whole && number.full()) {
            const size_t words = field.must.size() + 1;
            field.must.resize(words);
            field.may.resize(words);
            field.z.resize(words);
            number.widen(field.planes());
        }
        return number.take(c);
    });
    number.finish();
    field.digit_bits = number.digit_bits();
    return number.digits() != 0;
}

// Stores what the conversion `conv` read into its destination, converted to its type as a cast
// converts it (docs/LRM_NOTES.md, note 267). A value shorter than a packed destination is
// zero-extended, also when its first digit is x or z, which the LRM leaves open.
void store_field(const rt_scan_arg& a, char conv, ScanField& field) {
    const auto words = static_cast<uint32_t>(field.must.size());
    const bool real  = clotho::ScanSpec::is_real(conv);
    if ((a.flags & rt_scan_string) != 0) {
        assert(a.str != nullptr && "a string destination carries its handle");
        assert(!real && "a real number does not convert to a string");
        if (conv == 's') {
            store_string_value(a.str, field.text.data(), field.text.size(), a.site);
        } else {
            const std::string s = numeric_to_string(field.must.data(), words, conv == 'd', field.digit_bits);
            rt_string_assign_bytes(a.str, s.data(), s.size(), a.site);
        }
        return;
    }
    if ((a.flags & rt_scan_real) != 0) {
        assert(conv != 's' && "text does not convert to a real");
        if (a.width == 32) {
            const float v =
              real ? static_cast<float>(field.real) : wide_to_float(field.must.data(), words * 64, conv == 'd');
            std::memcpy(a.mm, &v, sizeof(v));
        } else {
            const double v = real ? field.real : wide_to_double(field.must.data(), words * 64, conv == 'd');
            std::memcpy(a.mm, &v, sizeof(v));
        }
        return;
    }
    if (real) {
        if (std::isinf(field.real)) {
            field.set_unknown(); // no integer is nearest to it
        }
        if (!field.unknown) {
            real_to_words(field.real, field.must.data(), words);
            field.may = field.must;
        }
    }
    if (conv == 's') {
        // Right-justified (byte 0 is the last character) and cut to the width.
        const size_t keep = std::min(field.text.size(), field.must.size() * 8);
        for (size_t k = 0; k < keep; ++k) {
            const auto c = static_cast<uint8_t>(field.text[field.text.size() - 1 - k]);
            field.must[k / 8] |= static_cast<uint64_t>(c) << (8 * (k % 8));
        }
        std::copy(field.must.begin(), field.must.end(), field.may.begin());
    }
    const bool narrow = (a.flags & rt_scan_narrow) != 0;
    if (a.width > 64) {
        write_word_planes_wide(a.mm, a.z, a.width, field.must.data(), field.may.data(), field.z.data(), narrow);
    } else {
        write_word_planes(a.mm, a.z, a.width, field.must[0], field.may[0], field.z[0], narrow);
    }
}

// The $fscanf / $sscanf engine (LRM §21.3.4). Walks `fmt`, matching literal text
// and whitespace against `src` and converting each %-directive into the next
// output descriptor. Supports d/o/b/h/x (with x/z digits), e/f/g, c, and s, plus `*` suppression and an optional maximum
// field width. Returns the number of stored conversions, or -1 if the input is exhausted before the first conversion
// (matching $fscanf's EOF result). Unsupported conversions are rejected by the frontend, so `fmt` only carries the
// above.
int32_t scan_run(ScanSource& src, std::string_view fmt, uint32_t argc, const rt_scan_arg* args) {
    uint32_t ai    = 0;
    int32_t  count = 0;
    // The clause's two failure kinds (LRM 21.3.4.3): the scan returns EOF (-1)
    // only when input ENDS before the first matching failure or conversion.
    // `input_failed` marks a directive that hit EOF before matching anything;
    // `converted` marks a completed conversion, including a %*-suppressed one
    // (a matched literal is neither). A conflicting non-EOF character is a
    // matching failure and yields the count, so $sscanf("abc", "%d") is 0,
    // while $sscanf("", "%d") is -1.
    bool input_failed = false;
    bool converted    = false;

    uint32_t words = 1; // of the widest packed target
    for (uint32_t k = 0; k < argc; ++k) {
        words = std::max(words, plane_words(args[k].width));
    }
    ScanField field(words);

    const char* const end = fmt.data() + fmt.size();
    for (const char* p = fmt.data(); p != end; ++p) {
        // A null character of the control string is white space for $sscanf, as one of
        // the input is, and an ordinary character for $fscanf.
        if (src.is_ws(static_cast<unsigned char>(*p))) {
            skip_ws(src);
            continue;
        }
        if (*p != '%') {
            const int c = src.get();
            if (c != static_cast<unsigned char>(*p)) {
                if (c == EOF) {
                    input_failed = true;
                }
                src.unget(c);
                break; // literal mismatch (or EOF) ends the scan
            }
            continue;
        }

        if (++p == end) {
            break;
        }
        if (*p == '%') {
            // LRM 21.3.4.3: white space leading a descriptor is ignored, and Table 21-7 lists %.
            skip_ws(src);
            const int c = src.get();
            if (c != '%') {
                if (c == EOF) {
                    input_failed = true;
                }
                src.unget(c);
                break;
            }
            continue;
        }

        const clotho::ScanSpec spec = clotho::parse_scan_spec({ p, static_cast<size_t>(end - p) });
        if (!spec.ok) {
            break;
        }
        p += spec.length - 1;
        const char               conv = spec.conv;
        const rt_scan_arg* const dest = !spec.suppress && ai < argc ? &args[ai] : nullptr;

        field.clear();
        bool ok = false;
        if (conv == 'c') {
            const int c = src.get();
            if (c != EOF) {
                field.must[0] = field.may[0] = static_cast<uint8_t>(c);
                ok                           = true;
            }
            input_failed = !ok;
        } else if (conv == 's') {
            skip_ws(src);
            int c;
            while ((c = src.get()) != EOF && !src.is_ws(c) && (spec.width == 0 || field.text.size() < spec.width)) {
                field.text.push_back(static_cast<char>(c));
            }
            src.unget(c);
            // After the white space any character is one of the text, so without one the input ended.
            ok           = !field.text.empty();
            input_failed = !ok;
        } else {
            skip_ws(src);
            ok = read_number(src, conv, spec.width, dest, field, input_failed);
        }
        converted = converted || ok;

        if (!ok) {
            break; // conversion failed; stop like C scanf
        }
        if (!spec.suppress) {
            if (dest == nullptr) {
                break; // more conversions than output args
            }
            store_field(*dest, conv, field);
            ++ai;
            ++count;
        }
    }

    // LRM 21.3.4.3: EOF (-1) only when input ends before the first matching
    // failure or conversion; a matching failure returns the count (possibly 0).
    return (count == 0 && !converted && input_failed) ? -1 : count;
}

} // namespace

extern "C" int32_t rt_fscanf(int32_t fd, const char* fmt, uint32_t fmt_len, uint32_t argc, const rt_scan_arg* args) {
    io_ensure_init();
    return read_op(fd, -1, [&](Stream& s) {
        ScanSource src;
        src.file = &s;
        return scan_run(src, { fmt, fmt_len }, argc, args);
    });
}

extern "C" int32_t rt_sscanf(const char*        buf,
                             uint32_t           len,
                             int32_t            fwd,
                             uint32_t           unknown,
                             const char*        fmt,
                             uint32_t           fmt_len,
                             uint32_t           argc,
                             const rt_scan_arg* args) {
    // LRM 21.3.4.3: a str argument with an x or z bit is EOF, and nothing is read from it.
    if (unknown != 0) {
        return -1;
    }
    // The source is a packed-ASCII vector (reversed) or a dynamic string (fwd,
    // natural order); reconstruct the string, then scan it.
    const std::string s = read_ascii_arg(buf, len, fwd);
    ScanSource        src;
    src.buf = reinterpret_cast<const uint8_t*>(s.data());
    src.len = s.size();
    return scan_run(src, { fmt, fmt_len }, argc, args);
}

extern "C" void rt_timeformat_init(uint64_t tick_fs, int32_t default_units) {
    timeformat.tick_fs   = tick_fs == 0 ? 1 : tick_fs;
    timeformat.units     = default_units;
    timeformat.precision = 0;
    timeformat.min_width = 20;
    timeformat.suffix.clear();
}

extern "C" void
rt_timeformat_set(int32_t units, int32_t precision, const char* suffix, uint32_t suffix_len, int32_t min_width) {
    timeformat.units     = units;
    timeformat.precision = precision;
    timeformat.min_width = min_width;
    timeformat.suffix.assign(suffix, suffix_len);
}

extern "C" void rt_fflush(int32_t desc, int32_t has_arg) {
    io_ensure_init();
    const auto flush = [](Stream& s, uint32_t) { s.record(s.flush()); };
    if (has_arg != 0) {
        for_each_stream(desc, flush);
        return;
    }
    // No-argument $fflush: every open stream records its own outcome, then nullptr
    // flushes the C stdio buffers no descriptor names.
    for_each_stream(~kFdBit, flush);
    for (uint32_t idx = 0; idx < fd_streams.size(); ++idx) {
        for_each_stream(kFdBit | static_cast<int32_t>(idx), flush);
    }
    std::fflush(nullptr);
}
namespace {

// Destination geometry for a bulk memory load, shared by $readmem and $fread: the
// `count` leaves of the words that exist, each `width` bits in a slot of `stride`
// bytes whose must|may word is at the slot's start (`mm_base` + its offset) and whose
// z word is at `z_base` + the same offset. A 2-state memory (four_state=false) has no
// z plane and stores x/z as 0. A scalar target is just count == 1.
struct MemDest {
    uint8_t* mm_base;
    uint8_t* z_base;
    uint32_t stride;
    int64_t  count;
    uint32_t width;
    bool     four_state;
    // A narrow 2-state memory stores the bare iW value per element (no packed
    // must|may word, no z).
    bool narrow = false;
    // The words of a queue sit in its ring (`cap` != 0): the leaves come `leaves` to a
    // word, and the word w places after the first that exists is at ring slot
    // `head` + w, less `cap` when that reaches it, counted from the plane bases.
    // Otherwise the leaves are contiguous from the bases.
    uint64_t leaves = 1;
    uint64_t head   = 0;
    uint64_t cap    = 0;
};

// Byte offset from the plane bases of leaf `idx`, counted from the first leaf that
// exists. A word that exists is one of the queue's `len` <= `cap` elements, and
// `head` < `cap`.
size_t leaf_offset(const MemDest& d, int64_t idx) {
    const auto i = static_cast<uint64_t>(idx);
    if (d.cap == 0) {
        return i * d.stride;
    }
    const uint64_t slot = ring_slot(d.head, d.cap, i / d.leaves);
    return (slot * d.leaves + i % d.leaves) * d.stride;
}

// Write one element's value planes at storage index `idx` (bounds-checked). A null
// z_base (a never-z / z-elided memory) yields a null z pointer — not an offset from
// null — so write_word_planes skips the z write.
void mem_write(const MemDest& d, int64_t idx, uint64_t must, uint64_t may, uint64_t z) {
    if (idx < 0 || idx >= d.count) {
        return;
    }
    if (!d.four_state) {
        may = must;
        z   = 0;
    }
    const size_t off = leaf_offset(d, idx);
    uint8_t*     zp  = d.z_base != nullptr ? d.z_base + off : nullptr;
    write_word_planes(d.mm_base + off, zp, d.width, must, may, z, d.narrow);
}

// Wide (> 64-bit element) sibling of mem_write. The planes are little-endian word
// arrays (plane_words(d.width) words); write_word_planes_wide masks them in place.
void mem_write_wide(const MemDest& d, int64_t idx, uint64_t* must, uint64_t* may, uint64_t* z) {
    if (idx < 0 || idx >= d.count) {
        return;
    }
    const uint32_t words = plane_words(d.width);
    if (!d.four_state) {
        std::memcpy(may, must, words * sizeof(uint64_t));
        std::memset(z, 0, words * sizeof(uint64_t));
    }
    const size_t off = leaf_offset(d, idx);
    uint8_t*     zp  = d.z_base != nullptr ? d.z_base + off : nullptr;
    write_word_planes_wide(d.mm_base + off, zp, d.width, must, may, z, d.narrow);
}

// Map a declared-range address to a 0-based storage index: an ascending range
// counts up from decl_left, a descending range counts down from it.
int64_t norm_addr(int64_t decl_left, int64_t decl_right, int64_t addr) {
    return decl_left <= decl_right ? addr - decl_left : decl_left - addr;
}

// The leaves of one word of a memory's highest dimension, in the order a $readmem
// file and a $fread byte stream give them (LRM 21.4.3): row-major over the lower
// dimensions, each from its lowest address to its highest. `inner` holds those
// dimensions' declared (left, right) pairs, outermost first. Storage is row-major
// from each dimension's left bound, so a descending dimension is walked backward. A
// memory of one dimension has none, and one leaf per word.
class RowOrder {
public:
    RowOrder(const int64_t* inner, uint32_t dims) {
        int64_t stride = 1;
        for (uint32_t k = dims; k-- > 0;) {
            const int64_t left  = inner[2 * size_t{ k }];
            const int64_t right = inner[2 * size_t{ k } + 1];
            const int64_t size  = (left <= right ? right - left : left - right) + 1;
            const bool    down  = left > right;
            dims_.push_back(Dim{ size, down ? -stride : stride });
            if (down) {
                first_ += (size - 1) * stride;
            }
            stride *= size;
        }
        leaves_ = stride;
        digit_.assign(dims_.size(), 0);
        offset_ = first_;
    }

    // Leaves in one word.
    int64_t leaves() const {
        return leaves_;
    }

    // Storage offset of the current leaf from the first storage slot of its word.
    int64_t offset() const {
        return offset_;
    }

    // Step to the next leaf of the word. False after the last one, where the order is
    // back at the first leaf.
    bool next() {
        for (size_t j = 0; j < dims_.size(); ++j) {
            offset_ += dims_[j].step;
            if (++digit_[j] < dims_[j].size) {
                return true;
            }
            digit_[j] = 0;
            offset_ -= dims_[j].step * dims_[j].size;
        }
        return false;
    }

    // Back to the first leaf, abandoning a word that was not completed.
    void restart() {
        std::fill(digit_.begin(), digit_.end(), 0);
        offset_ = first_;
    }

private:
    struct Dim {
        int64_t size;
        // Storage offset of one address step up: negative for a descending dimension.
        int64_t step;
    };
    // Innermost first, the order the odometer carries in.
    std::vector<Dim>     dims_;
    std::vector<int64_t> digit_;
    int64_t              leaves_ = 1;
    // Offset of the leaf at every dimension's lowest address.
    int64_t first_  = 0;
    int64_t offset_ = 0;
};

// A bulk load fills a destination that the file loops below (load_words, read_words) see only as
// the range of its addresses, which of them have storage, and where the numbers go. Two are:
// the words of an unpacked array, and an associative array, whose element for an address is
// created by the first number loaded into it (LRM 21.4.1).
//
// `lo` / `hi` bound the addresses and `left` / `right` name that range in a report; `first` is
// where a load that names no start begins, `bounded` says `hi` ends a range that a file is meant
// to fill, and `words` is the number of addresses `lo` through `hi` hold. `open` selects the
// word at an address as the one `put` fills (false: it has no storage), `put` stores the planes
// of one of its leaves, and `changed` counts what the load altered.

// Store the planes of leaf `idx` of `d`.
void mem_put(const MemDest& d, int64_t idx, uint64_t* must, uint64_t* may, uint64_t* z) {
    if (d.width > 64) {
        mem_write_wide(d, idx, must, may, z);
    } else {
        mem_write(d, idx, must[0], may[0], z[0]);
    }
}

// XORed into an address, makes unsigned comparison order signed numbers.
constexpr uint64_t kSignedOrder = uint64_t{ 1 } << 63;

// The words of an unpacked array, or of the part of it that has storage.
class ArrayWords {
public:
    // `track` has `put` compare a leaf's slot before and after, for `changed`.
    ArrayWords(const MemDest& dest, int64_t decl_left, int64_t decl_right, int64_t lo_word, int64_t word_count,
               bool track)
      : dest_(dest)
      , left_(decl_left)
      , right_(decl_right)
      , lo_word_(lo_word)
      , word_count_(word_count)
      , before_(track ? dest.stride : 0) {}

    int64_t left() const {
        return left_;
    }
    int64_t right() const {
        return right_;
    }
    int64_t lo() const {
        return std::min(left_, right_);
    }
    int64_t hi() const {
        return std::max(left_, right_);
    }
    int64_t words() const {
        return hi() - lo() + 1;
    }
    // The default start is the lowest address of the memory (LRM 21.4).
    int64_t first() const {
        return lo();
    }
    bool bounded() const {
        return true;
    }
    uint64_t flip() const {
        return kSignedOrder;
    }
    // The address a file's `@` number stands for.
    int64_t address(uint64_t bits) const {
        return static_cast<int64_t>(bits);
    }

    bool open(int64_t addr) {
        row_ = norm_addr(left_, right_, addr);
        return row_ >= lo_word_ && row_ < lo_word_ + word_count_;
    }

    // The planes of the leaves, and the index in them of leaf `leaf` of the word `open` selected.
    const MemDest& dest() const {
        return dest_;
    }
    int64_t index(int64_t leaf) const {
        return (row_ - lo_word_) * static_cast<int64_t>(dest_.leaves) + leaf;
    }

    void put(int64_t leaf, uint64_t* must, uint64_t* may, uint64_t* z) {
        const int64_t idx = index(leaf);
        stored_           = true;
        if (before_.empty()) {
            mem_put(dest_, idx, must, may, z);
            return;
        }
        // A leaf's slot holds both of its planes, so its `stride` bytes before and after
        // the write tell whether the value changed.
        uint8_t* const slot = dest_.mm_base + leaf_offset(dest_, idx);
        std::memcpy(before_.data(), slot, dest_.stride);
        mem_put(dest_, idx, must, may, z);
        if (std::memcmp(before_.data(), slot, dest_.stride) != 0) {
            ++changed_;
        }
    }

    uint32_t changed() const {
        return changed_;
    }

    bool stored() const {
        return stored_;
    }

private:
    MemDest              dest_;
    int64_t              left_;
    int64_t              right_;
    int64_t              lo_word_;
    int64_t              word_count_;
    std::vector<uint8_t> before_;
    int64_t              row_     = 0;
    bool                 stored_  = false;
    uint32_t             changed_ = 0;
};

// An associative array of integral index (LRM 21.4.1): every address of the index type names an
// element, which a load creates when it is not there. An element is `leaves` slots of `stride`
// bytes, the z plane `z_off` bytes into a slot (MemDest is the same layout for one element).
// An address is the index value, a 64-bit number: a signed index covers the numbers that fit
// its width and an unsigned one those from 0, so the addresses of a wider index stop at the
// 64-bit limits.
class AssocWords {
public:
    AssocWords(rt_assoc*            h,
               const rt_elem_ops*   ops,
               const rt_alloc_site* alloc,
               uint32_t             key_width,
               bool                 key_signed,
               uint32_t             stride,
               uint32_t             width,
               uint32_t             z_off,
               bool                 four_state,
               bool                 narrow,
               int64_t              leaves,
               bool                 track)
      : h_(h)
      , ops_(ops)
      , alloc_(alloc)
      , key_width_(key_width)
      , key_signed_(key_signed)
      , z_off_(z_off)
      , key_field_(key_field(key_width, key_signed))
      , key_table_{ rt_key_encode, &key_field_, 1, (uint64_t{ key_width } + 7) / 8 }
      , dest_{ nullptr, nullptr, stride, leaves, width, four_state, narrow, static_cast<uint64_t>(leaves), 0, 0 }
      , index_((key_width + 63) / 64)
      , before_(track ? stride : 0)
      , num_before_(rt_assoc_num(h)) {}
    // `key_table_` points into the object.
    AssocWords(const AssocWords&)            = delete;
    AssocWords& operator=(const AssocWords&) = delete;

    int64_t lo() const {
        if (!key_signed_) {
            return 0;
        }
        return key_width_ >= 64 ? INT64_MIN : -static_cast<int64_t>(uint64_t{ 1 } << (key_width_ - 1));
    }
    int64_t hi() const {
        if (key_signed_) {
            return key_width_ >= 64 ? INT64_MAX : static_cast<int64_t>((uint64_t{ 1 } << (key_width_ - 1)) - 1);
        }
        return key_width_ >= 64 ? static_cast<int64_t>(~uint64_t{ 0 })
                                : static_cast<int64_t>((uint64_t{ 1 } << key_width_) - 1);
    }
    int64_t left() const {
        return lo();
    }
    int64_t right() const {
        return hi();
    }
    int64_t words() const {
        const uint64_t n = static_cast<uint64_t>(hi()) - static_cast<uint64_t>(lo()) + 1;
        return n == 0 || n > static_cast<uint64_t>(INT64_MAX) ? INT64_MAX : static_cast<int64_t>(n);
    }
    // The LRM names no default start for an array with no lowest address (note 70 of
    // docs/LRM_NOTES.md): a load that names none counts up from 0.
    int64_t first() const {
        return 0;
    }
    // The highest address is the largest index, not the end of a range to fill.
    bool bounded() const {
        return false;
    }
    // A file's `@` number is read in the width of the index, two's complement for a signed one:
    // `@ff` is -1 for a `byte` index, which is how a $writememh writes it
    // (docs/LRM_NOTES.md note 70).
    int64_t address(uint64_t bits) const {
        if (key_signed_ && key_width_ < 64 && (bits >> (key_width_ - 1)) == 1) {
            bits |= ~uint64_t{ 0 } << key_width_;
        }
        return static_cast<int64_t>(bits);
    }

    // Creates the element at `addr`, if the index type has that address.
    bool open(int64_t addr) {
        if (!has_address(addr)) {
            return false;
        }
        // The index as a 2-state variable of its type holds it, extended by its own signedness
        // to whole words.
        std::fill(index_.begin(), index_.end(), key_signed_ && addr < 0 ? ~uint64_t{ 0 } : 0);
        index_[0] = static_cast<uint64_t>(addr);
        select(static_cast<uint8_t*>(rt_assoc_put_raw(h_, ops_, index_.data(), &key_table_, alloc_)));
        return true;
    }

    // The elements there are, for a write, which creates none: `f(key, len)` for the key of
    // each, in ascending index order or (`down`) descending.
    template<typename F>
    void for_each_key(bool down, F&& f) {
        const uint8_t* key  = nullptr;
        uint32_t       len  = 0;
        const auto     edge = down ? rt_assoc_last : rt_assoc_first;
        const auto     step = down ? rt_assoc_prev : rt_assoc_next;
        for (bool more = edge(h_, &key, &len) != 0; more; more = step(h_, key, len, &key, &len) != 0) {
            f(key, len);
        }
    }

    // The index of `key` as an address, in the 64 bits of an `@` number, and whether it is below
    // zero; false when it does not fit, which an index wider than 64 bits can.
    bool decode(const uint8_t* key, uint32_t len, int64_t& addr, bool& negative) {
        rt_key_decode(&key_table_, key, len, index_.data(), alloc_);
        // The index has no bits above its width here.
        const uint32_t top = (key_width_ - 1) % 64;
        negative           = key_signed_ && ((index_.back() >> top) & 1u) != 0;
        if (key_width_ <= 64) {
            addr = address(index_[0]);
            return true;
        }
        if (negative) {
            index_.back() |= ~uint64_t{ 0 } << top; // the sign, up to the word
        }
        addr                = static_cast<int64_t>(index_[0]);
        const uint64_t sign = negative ? ~uint64_t{ 0 } : 0;
        const bool     high = std::all_of(index_.begin() + 1, index_.end(), [&](uint64_t w) { return w == sign; });
        return high && (!key_signed_ || (index_[0] >> 63) == (sign >> 63));
    }

    // Whether `addr`, the 64 bits of a task's argument, is a value of the index type.
    bool has_address(int64_t addr) const {
        if (key_signed_) {
            return addr >= lo() && addr <= hi();
        }
        return key_width_ >= 64 || static_cast<uint64_t>(addr) >> key_width_ == 0;
    }
    // The order of the addresses, as AddressRange takes it, and the two ends of that order: the
    // indices of an unsigned type are unsigned numbers.
    uint64_t flip() const {
        return key_signed_ ? kSignedOrder : 0;
    }
    int64_t lowest() const {
        return static_cast<int64_t>(flip());
    }
    int64_t highest() const {
        return static_cast<int64_t>(~flip());
    }

    // The `@` number of address `addr`, which `address` reads back.
    uint64_t digits_of(int64_t addr) const {
        const auto bits = static_cast<uint64_t>(addr);
        return key_width_ < 64 ? bits & ((uint64_t{ 1 } << key_width_) - 1) : bits;
    }

    // Make the element at `entry` the one `put` fills and `dest` describes.
    void select(uint8_t* entry) {
        dest_.mm_base = entry;
        dest_.z_base  = dest_.four_state ? entry + z_off_ : nullptr;
    }
    void select(const uint8_t* key, uint32_t len) {
        select(static_cast<uint8_t*>(rt_assoc_get_ptr(h_, key, len)));
    }
    const MemDest& dest() const {
        return dest_;
    }

    void put(int64_t leaf, uint64_t* must, uint64_t* may, uint64_t* z) {
        if (before_.empty()) {
            mem_put(dest_, leaf, must, may, z);
            return;
        }
        uint8_t* const slot = dest_.mm_base + leaf_offset(dest_, leaf);
        std::memcpy(before_.data(), slot, dest_.stride);
        mem_put(dest_, leaf, must, may, z);
        if (std::memcmp(before_.data(), slot, dest_.stride) != 0) {
            ++changed_;
        }
    }

    // An element the load created counts as a change, whatever it was loaded with.
    uint32_t changed() const {
        return changed_ + static_cast<uint32_t>(rt_assoc_num(h_) - num_before_);
    }

private:
    static rt_key_field key_field(uint32_t key_width, bool key_signed) {
        rt_key_field field{};
        field.kind      = rt_key_field_bits;
        field.width     = key_width;
        field.word      = static_cast<uint32_t>((key_width + 63) / 64 * sizeof(uint64_t));
        field.is_signed = key_signed ? 1 : 0;
        field.count     = 1;
        return field;
    }

    rt_assoc*            h_;
    const rt_elem_ops*   ops_;
    const rt_alloc_site* alloc_;
    uint32_t             key_width_;
    bool                 key_signed_;
    uint32_t             z_off_;
    rt_key_field          key_field_;
    rt_key_table          key_table_;
    MemDest              dest_;
    std::vector<uint64_t> index_;
    std::vector<uint8_t> before_;
    uint64_t             num_before_;
    uint32_t             changed_ = 0;
};

// What a $readmem or a $writemem names, beside the array.
struct LoadArgs {
    bool                hex;
    bool                has_start;
    bool                has_finish;
    int64_t             start;
    int64_t             finish;
    uint32_t            width;
    const std::string&  task;
    const std::string&  path;
    const rt_loc*       site;
    // A `start` or `finish` with an x or z bit, or too large for an address.
    bool bad_address = false;
};

// The addresses a $readmem or $writemem takes (LRM 21.4): `start` through `finish`, descending
// when `finish` is below, up to the highest address from a `start` alone, else all of the array
// from its lowest. `flip` gives their order (kSignedOrder, or 0 for unsigned numbers).
struct AddressRange {
    int64_t  first; // `start`, or the lowest address of the array
    int64_t  last;  // `finish`, or the highest
    bool     down;
    uint64_t flip;

    int64_t step() const {
        return down ? -1 : 1;
    }
    bool contains(int64_t addr) const {
        const auto rank = [&](int64_t at) { return static_cast<uint64_t>(at) ^ flip; };
        return rank(addr) >= rank(down ? last : first) && rank(addr) <= rank(down ? first : last);
    }
};

AddressRange address_range(const LoadArgs& a, int64_t lowest, int64_t highest, uint64_t flip = kSignedOrder) {
    const bool down =
      a.has_finish && (static_cast<uint64_t>(a.finish) ^ flip) < (static_cast<uint64_t>(a.start) ^ flip);
    return { a.has_start ? a.start : lowest, a.has_finish ? a.finish : highest, down, flip };
}

// Whether the task's `start` or `finish` is an error, which it reports: one that is no address
// (`a.bad_address`), or one `has` says the array, whose addresses `where` names, does not have.
// `nothing` says what the error leaves undone, and `is_unsigned` that the addresses are unsigned
// numbers.
template<typename Has>
bool rejects_addresses(const LoadArgs&    a,
                       Has&&              has,
                       const std::string& where,
                       const char*        nothing,
                       bool               is_unsigned = false) {
    if (a.bad_address) {
        mem_load_report(
          a.site,
          true,
          fmt::format("{}: the start or finish address has an x or z bit or is outside the addresses of the array",
                      a.task),
          nothing);
        return true;
    }
    const auto outside = [&](bool given, int64_t at, const char* which) {
        if (!given || has(at)) {
            return false;
        }
        const std::string address = is_unsigned ? fmt::to_string(static_cast<uint64_t>(at)) : fmt::to_string(at);
        mem_load_report(
          a.site, true, fmt::format("{}: {} address {} is outside {}", a.task, which, address, where), nothing);
        return true;
    };
    return outside(a.has_start, a.start, "start") || outside(a.has_finish, a.finish, "finish");
}

// The bytes of the file at `path`; false, with a report, when it cannot be opened.
bool read_text_file(const std::string& path, std::vector<char>& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        std::fprintf(stderr, "$readmem: cannot open file '%s'\n", path.c_str());
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long sz = std::ftell(f);
    std::rewind(f);
    out.resize(sz > 0 ? static_cast<size_t>(sz) : 0);
    if (!out.empty()) {
        out.resize(std::fread(out.data(), 1, out.size(), f));
    }
    std::fclose(f);
    return true;
}

// The numbers of a $readmemh / $readmemb file, loaded into `sink` (LRM 21.4). `order` walks the
// leaves of one of its words. The load can end early, at text the file shall not hold or an
// address outside the range the task names (errors) or at a number past its end (a warning);
// what it loaded stays.
template<typename Sink>
void load_words(Sink& sink, RowOrder& order, const std::vector<char>& buf, const LoadArgs& a) {
    const std::string& task = a.task;
    const std::string& path = a.path;

    // Iteration runs in declared-address space, not storage-index space (LRM
    // §21.4). The default start is the *lowest* address and loading proceeds upward
    // toward the highest, regardless of the range direction; a start-only form also
    // goes upward; a start>finish pair decrements. The direction persists across any
    // @addr directive in the file.
    const uint64_t     flip  = sink.flip();
    const auto         rank  = [&](int64_t at) { return static_cast<uint64_t>(at) ^ flip; };
    int64_t            addr  = a.has_start ? a.start : sink.first();
    const AddressRange range = address_range(a, sink.lo(), sink.hi(), flip);
    const int64_t      dir   = range.step();
    // Loading stops at the finish address (if given) else the highest address; data
    // beyond that bound is ignored with a warning (LRM §21.4).
    const int64_t end = range.last;

    // The value planes, allocated once and reused per token.
    const uint32_t        words = plane_words(a.width);
    std::vector<uint64_t> must(words);
    std::vector<uint64_t> may(words);
    std::vector<uint64_t> z(words);

    // The numbers the range the task names holds, one for each leaf of each of its words. A
    // file of another count is warned of, unless it gives addresses of its own (LRM 21.4). An
    // array with no end to fill, an associative array loaded from a start alone, has none.
    const int64_t           leaves      = order.leaves();
    const bool              forward     = dir > 0 ? rank(end) >= rank(addr) : rank(addr) >= rank(end);
    const unsigned __int128 range_words =
      forward ? static_cast<unsigned __int128>(dir > 0 ? rank(end) - rank(addr) : rank(addr) - rank(end)) + 1 : 0;
    const unsigned __int128 expected = range_words * static_cast<unsigned __int128>(leaves);
    const bool              counted      = a.has_finish || sink.bounded();
    bool                    past_end     = !forward;
    bool                    warned_extra = false;

    // The word the numbers are filling, once its first has arrived. `row_ok` says it
    // names storage: an address outside the memory is reported once for its word, and
    // the numbers that fall in it are dropped.
    bool in_row = false;
    bool row_ok = false;
    // The numbers of the file seen, whether it gives an address of its own, and whether an
    // error or the end of the range cut it short.
    int64_t numbers = 0;
    bool    saw_at  = false;
    bool    cut     = false;

    const size_t n = buf.size();
    size_t       i = 0;

    // LRM 21.4: the file holds white space (a carriage return being part of a newline),
    // comments, numbers and `@` addresses, and white space or comments separate the
    // numbers. Anything else is an error that ends the load, as an address outside the
    // range is.
    // Format an address in diagnostics using the signedness of the sink's address space.
    const auto fmt_addr = [&](int64_t at) {
        return flip == 0 ? fmt::to_string(static_cast<uint64_t>(at)) : fmt::to_string(at);
    };
    const auto space   = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f'; };
    const auto comment = [&](size_t k) {
        return buf[k] == '/' && k + 1 < n && (buf[k + 1] == '/' || buf[k + 1] == '*');
    };
    // Whether a number or an address can end before `k`.
    const auto ends = [&](size_t k) { return k == n || space(buf[k]) || buf[k] == '@' || comment(k); };
    // Report the error `what` the file has at `at`.
    const auto file_error = [&](size_t at, const std::string& what) {
        const auto line = 1 + std::count(buf.begin(), buf.begin() + static_cast<ptrdiff_t>(at), '\n');
        mem_load_report(a.site,
                        true,
                        fmt::format("{}: line {} of '{}' {}", task, line, path, what),
                        "the load stopped there, and the words before it are loaded");
        cut = true;
    };
    // The text from `at` up to white space, as a report quotes it.
    const auto quoted = [&](size_t at) {
        constexpr size_t limit = 32;
        std::string      text;
        for (size_t k = at; k < n && !space(buf[k]) && text.size() < limit; ++k) {
            text += buf[k] >= 0x20 && buf[k] < 0x7f ? buf[k] : '?';
        }
        return text;
    };

    while (i < n) {
        const char c = buf[i];
        if (space(c)) {
            ++i;
            continue;
        }
        if (comment(i)) {
            if (buf[i + 1] == '/') {
                i += 2;
                while (i < n && buf[i] != '\n') {
                    ++i;
                }
                continue;
            }
            size_t k = i + 2;
            while (k + 1 < n && !(buf[k] == '*' && buf[k + 1] == '/')) {
                ++k;
            }
            if (k + 1 >= n) {
                file_error(i, "starts a comment that does not end");
                break;
            }
            i = k + 2;
            continue;
        }
        const size_t token = i;
        if (c == '@') {
            // Address directive @hexaddr (always hex, regardless of readmemh/b).
            ++i;
            uint64_t     at_bits = 0;
            NumberReader address(16, NumberReader::kDigits, { &at_bits, nullptr, nullptr, 1 });
            i = static_cast<size_t>(address.read(buf.data() + i, buf.data() + n) - buf.data());
            if (address.digits() == 0 || !ends(i)) {
                file_error(token, fmt::format("holds '{}', which is no address", quoted(token)));
                break;
            }
            if (address.overflowed()) {
                file_error(token, fmt::format("holds the address '{}', which does not fit in 64 bits", quoted(token)));
                break;
            }
            saw_at = true;
            // The address has to lie in the range the task names (LRM 21.4); one outside it
            // ends the load, and what was loaded before it stays.
            const int64_t at = sink.address(at_bits);
            if (!range.contains(at)) {
                mem_load_report(a.site,
                                true,
                                fmt::format("{}: address {} in '{}' is outside the address range [{}:{}] of the load",
                                            task,
                                            fmt_addr(at),
                                            path,
                                            fmt_addr(range.first),
                                            fmt_addr(end)),
                                "the load stopped there, and the words before it are loaded");
                cut = true;
                break;
            }
            // An address names a whole word of the highest dimension, so a word that
            // was only partly filled keeps its other leaves (LRM 21.4.3).
            addr         = at;
            past_end     = false;
            warned_extra = false;
            in_row       = false;
            order.restart();
            continue;
        }
        NumberReader number(a.hex ? 16 : 2, NumberReader::kUnknown, { must.data(), may.data(), z.data(), words });
        i = static_cast<size_t>(number.read(buf.data() + i, buf.data() + n) - buf.data());
        if (number.digits() == 0 || !ends(i)) {
            file_error(token, fmt::format("holds '{}', which is no number, address or comment", quoted(token)));
            break;
        }
        ++numbers;
        if (past_end) {
            // Past the finish / highest address: drop extra words in this run, then keep
            // scanning for a later @ address (LRM 21.4; docs/LRM_NOTES.md note 69).
            if (!warned_extra) {
                mem_load_report(
                  a.site,
                  false,
                  fmt::format(
                    "{}: '{}' holds more words than the range [{}:{}]", task, path, fmt_addr(range.first), fmt_addr(end)),
                  "the extra words are ignored");
                warned_extra = true;
            }
            continue;
        }
        if (!in_row) {
            row_ok = sink.open(addr);
            in_row = true;
            if (!row_ok) {
                mem_load_report(a.site,
                                false,
                                fmt::format("{}: address {} in '{}' names no element of the array",
                                            task,
                                            fmt_addr(addr),
                                            path),
                                "the words at it are dropped");
            }
        }
        if (row_ok) {
            sink.put(order.offset(), must.data(), may.data(), z.data());
        }
        if (!order.next()) {
            in_row = false;
            if (addr == end) {
                past_end = true;
            } else {
                addr += dir;
            }
        }
    }
    if (!cut && !saw_at && counted && static_cast<unsigned __int128>(numbers) < expected) {
        mem_load_report(
          a.site,
          false,
          fmt::format(
            "{}: '{}' holds fewer words than the range [{}:{}]", task, path, fmt_addr(range.first), fmt_addr(end)),
          "the other words keep their value");
    }
}

// The file of a $writememh / $writememb (LRM 21.5), written in large pieces. It exists from
// construction, empty, replacing one that was there ("there is no append mode").
class MemFile {
public:
    explicit MemFile(const LoadArgs& a)
      : args_(a)
      , f_(std::fopen(a.path.c_str(), "wb"))
      , words_(plane_words(a.width))
      , planes_(size_t{ 5 } * words_ + 1) {
        if (f_ == nullptr) {
            std::fprintf(stderr, "%s: cannot open file '%s' for writing\n", a.task.c_str(), a.path.c_str());
        }
    }
    MemFile(const MemFile&)            = delete;
    MemFile& operator=(const MemFile&) = delete;
    ~MemFile() {
        if (f_ == nullptr) {
            return;
        }
        flush();
        const bool failed = std::ferror(f_) != 0;
        if (std::fclose(f_) != 0 || failed) {
            std::fprintf(stderr, "%s: error writing file '%s'\n", args_.task.c_str(), args_.path.c_str());
        }
    }

    bool is_open() const {
        return f_ != nullptr;
    }

    // An `@` address line (LRM 21.5.3).
    void address(uint64_t at) {
        fmt::format_to(std::back_inserter(buf_), "@{:x}\n", at);
    }

    // The leaf at storage index `idx` of `d`, as a line of the digits $display gives it, as
    // many as the leaf's width holds.
    void leaf(const MemDest& d, int64_t idx) {
        uint64_t* const must = planes_.data();
        uint64_t* const xz   = must + words_;
        uint64_t* const z    = xz + words_;
        uint64_t* const raw  = z + words_;
        std::fill(planes_.begin(), planes_.end(), 0);
        const size_t off = leaf_offset(d, idx);
        if (d.narrow) {
            std::memcpy(must, d.mm_base + off, (d.width + 7) / 8);
        } else {
            // The must plane is the low `width` bits of the slot, the may plane the next.
            std::memcpy(raw, d.mm_base + off, (2 * size_t{ d.width } + 7) / 8);
            for (uint32_t k = 0; k < words_; ++k) {
                must[k] = raw[k];
                xz[k]   = raw[k] ^ bit_group(raw, 2 * words_ + 1, d.width + 64 * k, 64);
            }
            if (d.z_base != nullptr) {
                std::memcpy(z, d.z_base + off, (d.width + 7) / 8);
            }
        }
        line();
    }

    // A leaf of a word that does not exist, as a read of it gives it (LRM 7.4.5, Table 7-1):
    // x, or 0 in a 2-state array.
    void missing_leaf(bool four_state) {
        std::fill(planes_.begin(), planes_.end(), 0);
        if (four_state) {
            std::fill_n(planes_.begin() + words_, words_, ~uint64_t{ 0 });
        }
        line();
    }

private:
    void line() {
        const uint64_t* const must = planes_.data();
        render_digits(buf_, must, must + words_, must + 2 * size_t{ words_ }, words_, args_.width, args_.hex ? 4 : 1);
        buf_ += '\n';
        if (buf_.size() >= size_t{ 1 } << 16) {
            flush();
        }
    }
    void flush() {
        std::fwrite(buf_.data(), 1, buf_.size(), f_);
        buf_.clear();
    }

    const LoadArgs&       args_;
    std::FILE*            f_;
    uint32_t              words_;
    std::vector<uint64_t> planes_;
    std::string           buf_;
};

// The words of an unpacked array, written so that a load with the same arguments puts each back:
// `start` through `finish` in that order, up to the highest address from a `start` alone, else
// all of them from the lowest (the loading rules of LRM 21.4; 21.5 gives the syntax only). No
// addresses are written (21.5.3). `any` is false when there is no word to write; `fill` writes
// a word of the range that does not exist as x, as a read of it gives.
void write_words(ArrayWords& sink, RowOrder& order, const LoadArgs& a, bool any, bool fill, bool four_state) {
    MemFile file(a);
    if (!file.is_open() || !any) {
        return;
    }
    const AddressRange range = address_range(a, sink.lo(), sink.hi());
    for (int64_t addr = range.first;; addr += range.step()) {
        const bool exists = sink.open(addr);
        if (exists || fill) {
            order.restart();
            do {
                if (exists) {
                    file.leaf(sink.dest(), sink.index(order.offset()));
                } else {
                    file.missing_leaf(four_state);
                }
            } while (order.next());
        }
        if (addr == range.last) {
            break;
        }
    }
}

// The elements of an associative array, each after its address (LRM 21.5.3), in the order the
// task's addresses give (21.4): those `start` through `finish` name, or from `start` up. A
// `start` or `finish` that the index type has no value for is an error that leaves the file
// alone. An element whose index no 64-bit address holds is left out, with a warning.
void write_assoc_words(AssocWords& sink, RowOrder& order, const LoadArgs& a) {
    if (rejects_addresses(
          a,
          [&](int64_t at) { return sink.has_address(at); },
          "the index type of the array",
          "nothing was written",
          /*is_unsigned=*/sink.flip() == 0)) {
        return;
    }
    MemFile file(a);
    if (!file.is_open()) {
        return;
    }
    const AddressRange range = address_range(a, sink.lowest(), sink.highest(), sink.flip());
    sink.for_each_key(range.down, [&](const uint8_t* key, uint32_t len) {
        int64_t addr = 0;
        bool    negative = false;
        if (!sink.decode(key, len, addr, negative)) {
            // It is above every 64-bit address or below them all: in the range only without a
            // bound on that side.
            if (!a.has_start || (!a.has_finish && !negative)) {
                mem_load_report(a.site,
                                false,
                                fmt::format("{}: an index of the array has no 64-bit address", a.task),
                                fmt::format("its element is not written to '{}'", a.path));
            }
            return;
        }
        if (!range.contains(addr)) {
            return;
        }
        sink.select(key, len);
        file.address(sink.digits_of(addr));
        order.restart();
        do {
            file.leaf(sink.dest(), order.offset());
        } while (order.next());
    });
}

// The bytes of `f`, loaded into `sink` as $fread does (LRM 21.3.4.4): from `start` (default
// the first address), at most `max_count` words and never past the highest address. Returns the
// number of bytes read.
template<typename Sink>
int32_t read_words(Sink&         sink,
                   RowOrder&     order,
                   Stream&       f,
                   bool          has_start,
                   bool          has_count,
                   int64_t       start,
                   int64_t       max_count,
                   uint32_t      width,
                   const rt_loc* site,
                   uint64_t      now) {
    const uint32_t elem_bytes = (width + 7) / 8;
    const uint64_t flip       = sink.flip();
    const auto     rank       = [&](int64_t at) { return static_cast<uint64_t>(at) ^ flip; };
    const int64_t  hi         = sink.hi();
    int64_t        addr       = has_start ? start : sink.first();
    int64_t        remaining  = has_count ? max_count : sink.words();
    if (rank(addr) < rank(sink.lo()) || rank(addr) > rank(hi)) {
        // The file position stays where it was: no byte is consumed for an address
        // that names no element.
        rt_fread_range_report(site, addr, sink.left(), sink.right(), now);
        return 0;
    }

    // Bytes accumulate into a word array; a <= 64-bit element uses one word and
    // reduces to the scalar (val << 8) | byte path.
    const uint32_t        words = plane_words(width);
    std::vector<uint64_t> val(words);
    std::vector<uint64_t> may(words);
    std::vector<uint64_t> z(words, 0);

    int32_t bytes_read = 0;
    bool    eof        = false;
    bool    past_end   = false;
    while (!eof && !past_end && remaining > 0) {
        // The word is selected when its first byte has arrived, so that an array that is
        // not there does not get an element for the end of the file.
        bool opened = false;
        bool row_ok = false;
        do {
            std::fill(val.begin(), val.end(), 0);
            uint32_t nb = 0;
            while (nb < elem_bytes) {
                const int c = f.get();
                if (c == EOF) {
                    break;
                }
                wide_shl(val.data(), words, 8);
                val[0] |= static_cast<uint8_t>(c);
                ++nb;
                ++bytes_read;
            }
            if (nb == 0) {
                eof = true; // EOF before this leaf
                break;
            }
            // MSB-first: a short final leaf left-shifts so the bytes read occupy the
            // high end and the missing low bytes stay 0.
            wide_shl(val.data(), words, 8u * (elem_bytes - nb));
            if (!opened) {
                row_ok = sink.open(addr);
                opened = true;
            }
            if (row_ok) {
                // File bytes are all known (must == may, no z); the 2-state override of
                // the destination handles a narrow memory.
                std::copy(val.begin(), val.end(), may.begin());
                std::fill(z.begin(), z.end(), 0);
                sink.put(order.offset(), val.data(), may.data(), z.data());
            }
            if (nb < elem_bytes) {
                eof = true; // hit EOF mid-leaf
                break;
            }
        } while (order.next());
        if (addr == hi) {
            past_end = true;
        } else {
            ++addr;
        }
        --remaining;
    }
    return bytes_read;
}

} // namespace

// $readmemh / $readmemb (LRM §21.4). Loads a hex/binary text file into an unpacked
// array. The destination planes live in the JIT state buffer: leaf i's must|may word
// is at mm_base + i*stride, its z word at z_base + i*stride (the backend passes the
// two region bases, already offset to leaf 0). Each parsed token is assembled into
// u64 must / may / z accumulators (element width <= 64, enforced by the backend) and
// written through mem_write — no per-element allocation. Returns the number of
// leaves whose value the load changed, so the caller wakes the memory's waiters only
// when it did.
//
// `flags` bit9 makes it $writememh / $writememb (LRM 21.5): the same array and addresses are
// written to the file (write_words) and nothing is loaded; 0 is returned. bit10 (writes only)
// says the array is fixed-size or an indexed slice, so an address without storage is written as
// x. bit11 (writes only) says `start` or `finish` has an x or z bit or is too large.
//
// A memory of several unpacked dimensions is a run of words of its highest dimension,
// each a row of leaves (LRM 21.4.3): `decl_left` / `decl_right` are that dimension's
// declared bounds, `inner` / `inner_dims` the (left, right) pairs of the others. The
// file's numbers fill a word's leaves row-major, each dimension from its lowest
// address to its highest, and start, finish and @ addresses name whole words.
//
// Only the words at positions [lo_word, lo_word + word_count) of that dimension,
// counted from `decl_left`, have storage, and `mm_base` / `z_base` point at the first
// of them. That is all of them for a memory, and for a slice a part of it can hang off
// the array or the whole of it be invalid (LRM 7.4.5): a word with no storage is a
// word the file's numbers are dropped from, and a load that names no word does
// nothing, not even open the file.
//
// The addresses of the file lie in the range the task names (LRM 21.4): `start` through
// `finish`, `start` through the highest address of the array when only `start` is given,
// else all of the array. An `@` address outside it is an error that ends the load, and the
// words before it stay loaded. For a slice (`flags` bit6) `start` and `finish` themselves
// have to lie in the slice's range, or nothing is loaded.
//
// The words of a queue sit in its ring rather than one after another: a nonzero
// `ring_cap` makes `mm_base` / `z_base` point at the ring's slot 0 and the first word
// that exists lie at slot `ring_head`, the next at the slot after it, and so on
// around the ring.
extern "C" uint32_t rt_readmem(const char*    path_buf,
                               uint32_t       path_len,
                               uint8_t*       mm_base,
                               uint8_t*       z_base,
                               uint32_t       stride,
                               uint32_t       width,
                               const int64_t* inner,
                               uint32_t       inner_dims,
                               int64_t        decl_left,
                               int64_t        decl_right,
                               int64_t        lo_word,
                               int64_t        word_count,
                               int64_t        ring_head,
                               int64_t        ring_cap,
                               int64_t        start,
                               int64_t        finish,
                               uint32_t       flags,
                               const rt_loc*  site,
                               uint8_t*       stored) {
    const bool hex          = (flags & rt_mem_hex) != 0;
    const bool has_start    = (flags & rt_mem_start) != 0;
    const bool has_finish   = (flags & rt_mem_finish) != 0;
    const bool four_state   = (flags & rt_mem_four_state) != 0;
    const bool path_forward = (flags & rt_mem_path_forward) != 0;
    // A narrow 2-state memory stores a single iW element (no packed must|may word).
    const bool narrow      = (flags & rt_mem_narrow) != 0;
    const bool slice       = (flags & rt_mem_slice) != 0;
    const bool bad_address = (flags & rt_mem_bad_address) != 0;
    const bool write       = (flags & rt_mem_write) != 0;
    // A write of a fixed-size array or indexed slice, which has a word for each address whether
    // or not it has storage.
    const bool fill = (flags & rt_mem_fixed) != 0;
    // A write of an array of no words still empties the file.
    if (word_count <= 0 && !write) {
        return 0;
    }
    const std::string task = std::string(write ? "$writemem" : "$readmem") + (hex ? "h" : "b");
    const bool        any  = word_count > 0 || fill;

    // A string-object filename (path_forward) arrives as its bytes in natural
    // order; otherwise it is a right-justified packed-ASCII vector (byte 0 = last
    // character, high bytes zero padding), the same layout $fopen receives.
    const std::string path = path_forward ? std::string(path_buf, path_len) : unpack_string(path_buf, path_len);
    const LoadArgs    args{ hex, has_start, has_finish, start, finish, width, task, path, site, bad_address };

    // LRM 21.4: with slice syntax, start and finish "shall fall within the bounds of the
    // slice's range". An address outside it names nothing to load, so nothing is loaded. A whole
    // memory takes the same rule by analogy (docs/LRM_NOTES.md note 73; iverilog 13 agrees).
    // An empty container, or queue slice, that is written has no address at all.
    const bool no_address = word_count <= 0 && !fill;
    const auto within     = [&](int64_t at) {
        return !no_address && at >= std::min(decl_left, decl_right) && at <= std::max(decl_left, decl_right);
    };
    const std::string where = fmt::format("the {} range [{}:{}]", slice ? "slice" : "memory", decl_left, decl_right);
    if (rejects_addresses(args, within, where, write ? "nothing was written" : "nothing was loaded")) {
        return 0;
    }

    // The highest dimension is `word_count` words that exist, of `order.leaves()` leaves
    // each, and the leaves of the word at position p start at storage leaf
    // (p - lo_word) * leaves.
    RowOrder      order(inner, inner_dims);
    const int64_t leaves = order.leaves();
    const MemDest dest{ mm_base,
                        z_base,
                        stride,
                        word_count * leaves,
                        width,
                        four_state,
                        narrow,
                        static_cast<uint64_t>(leaves),
                        static_cast<uint64_t>(ring_head),
                        static_cast<uint64_t>(ring_cap) };
    ArrayWords    sink(dest, decl_left, decl_right, lo_word, word_count, /*track=*/!write);
    if (write) {
        write_words(sink, order, args, any, fill, four_state);
        return 0;
    }
    std::vector<char> buf;
    if (!read_text_file(path, buf)) {
        return 0;
    }
    load_words(sink, order, buf, args);
    if (stored != nullptr && sink.stored()) {
        *stored = 1;
    }
    return sink.changed();
}

extern "C" int32_t rt_fread(int32_t        fd,
                            uint8_t*       mm_base,
                            uint8_t*       z_base,
                            uint32_t       stride,
                            uint32_t       width,
                            uint32_t       four_state,
                            const int64_t* inner,
                            uint32_t       inner_dims,
                            int64_t        decl_left,
                            int64_t        decl_right,
                            int64_t        lo_word,
                            int64_t        word_count,
                            int64_t        ring_head,
                            int64_t        ring_cap,
                            int64_t        start,
                            int64_t        max_count,
                            uint32_t       flags,
                            const rt_loc*  site,
                            uint64_t       now) {
    // $fread (LRM §21.3.4): read raw bytes from `fd` into a memory (or a scalar, a
    // memory of one word), MSB-first per leaf. Fills from the `start` declared address
    // (default the lowest) toward the highest, at most `max_count` words and never
    // past the highest address. An address names a word of the memory's highest
    // dimension, a row of leaves for a memory of several, filled row-major (LRM
    // 21.4.3 gives that order, and `count` is in the same words). Shares the memory
    // destination substrate with $readmem, including which words have storage (see
    // rt_readmem): the bytes of a word with none are read and dropped, and a target
    // that names no word reads nothing. Only the byte source differs. Returns the
    // number of bytes read. A `start` outside the declared range reads nothing,
    // returns 0 and warns (docs/LRM_NOTES.md 55); `site` / `now` locate that warning.
    io_ensure_init();
    return read_op(fd, 0, [&](Stream& f) -> int32_t {
        if (word_count <= 0 || (flags & 64u) != 0) {
            return 0;
        }
        const bool has_start = (flags & 1u) != 0;
        const bool has_count = (flags & 2u) != 0;
        const bool narrow    = (flags & 4u) != 0;

        RowOrder      order(inner, inner_dims);
        const int64_t leaves = order.leaves();
        const MemDest dest{ mm_base,
                            z_base,
                            stride,
                            word_count * leaves,
                            width,
                            four_state != 0,
                            narrow,
                            static_cast<uint64_t>(leaves),
                            static_cast<uint64_t>(ring_head),
                            static_cast<uint64_t>(ring_cap) };
        ArrayWords    sink(dest, decl_left, decl_right, lo_word, word_count, /*track=*/false);
        return read_words(sink, order, f, has_start, has_count, start, max_count, width, site, now);
    });
}

// $readmemh / $readmemb into an associative array of integral index (LRM 21.4.1): loading an
// address creates the element of that index when it is not there. `handle` / `ops` are the array
// and its descriptor; `stride`, `width`, `inner` / `inner_dims` and the flags describe one
// element as rt_readmem describes a memory's leaves, the z plane `z_off` bytes into a slot, and
// a number is loaded into the leaf of the element at its address, row-major (LRM 21.4.3).
// `key_width` is the index's width. `flags` bit0=hex, bit1=has_start, bit2=has_finish,
// bit3=four_state, bit4=path_forward, bit5=narrow, bit7=signed index, bit8=names no array (a
// target that is invalid at run time: nothing is loaded, as for a word count of 0 in rt_readmem).
// A load that names no start begins at address 0 (docs/LRM_NOTES.md 70); the other rules
// of rt_readmem hold, the addresses being those of the index type. `alloc` locates the
// allocation of an element and `site` the load's reports. Returns the number of leaves the load
// changed, an element it created counting as one.
extern "C" uint32_t rt_readmem_assoc(const char*          path_buf,
                                     uint32_t             path_len,
                                     rt_assoc*            handle,
                                     const rt_elem_ops*   ops,
                                     uint32_t             key_width,
                                     uint32_t             stride,
                                     uint32_t             width,
                                     uint32_t             z_off,
                                     const int64_t*       inner,
                                     uint32_t             inner_dims,
                                     int64_t              start,
                                     int64_t              finish,
                                     uint32_t             flags,
                                     const rt_alloc_site* alloc,
                                     const rt_loc*        site) {
    const bool hex          = (flags & rt_mem_hex) != 0;
    const bool has_start    = (flags & rt_mem_start) != 0;
    const bool has_finish   = (flags & rt_mem_finish) != 0;
    const bool four_state   = (flags & rt_mem_four_state) != 0;
    const bool path_forward = (flags & rt_mem_path_forward) != 0;
    const bool narrow       = (flags & rt_mem_narrow) != 0;
    const bool key_signed   = (flags & rt_mem_signed_index) != 0;
    const bool bad_address  = (flags & rt_mem_bad_address) != 0;
    const bool write        = (flags & rt_mem_write) != 0;
    if ((flags & rt_mem_no_array) != 0) {
        return 0;
    }
    const std::string task = std::string(write ? "$writemem" : "$readmem") + (hex ? "h" : "b");
    const std::string path = path_forward ? std::string(path_buf, path_len) : unpack_string(path_buf, path_len);

    RowOrder       order(inner, inner_dims);
    AssocWords     sink(handle,
                        ops,
                        alloc,
                        key_width,
                        key_signed,
                        stride,
                        width,
                        z_off,
                        four_state,
                        narrow,
                        order.leaves(),
                        /*track=*/!write);
    const LoadArgs args{ hex, has_start, has_finish, start, finish, width, task, path, site, bad_address };
    if (write) {
        write_assoc_words(sink, order, args);
        return 0;
    }
    std::vector<char> buf;
    if (!read_text_file(path, buf)) {
        return 0;
    }
    load_words(sink, order, buf, args);
    return sink.changed();
}

// $fread into an associative array of integral index, as rt_readmem_assoc loads one: from the
// element at `start` (default 0), at most `max_count` of them, each the bytes of its leaves
// row-major. `flags` bit0=has_start, bit1=has_count, bit2=narrow, bit3=four_state, bit4=signed
// index, bit5=names no array, bit6=start has x or z. Returns the number of bytes read; a
// `start` the index type does not have reads nothing and warns, as for a memory.
extern "C" int32_t rt_fread_assoc(int32_t              fd,
                                  rt_assoc*            handle,
                                  const rt_elem_ops*   ops,
                                  uint32_t             key_width,
                                  uint32_t             stride,
                                  uint32_t             width,
                                  uint32_t             z_off,
                                  const int64_t*       inner,
                                  uint32_t             inner_dims,
                                  int64_t              start,
                                  int64_t              max_count,
                                  uint32_t             flags,
                                  const rt_alloc_site* alloc,
                                  const rt_loc*        site) {
    io_ensure_init();
    return read_op(fd, 0, [&](Stream& f) -> int32_t {
        if ((flags & (32u | 64u)) != 0) {
            return 0;
        }
        const bool has_start  = (flags & 1u) != 0;
        const bool has_count  = (flags & 2u) != 0;
        const bool narrow     = (flags & 4u) != 0;
        const bool four_state = (flags & 8u) != 0;
        const bool key_signed = (flags & 16u) != 0;

        RowOrder   order(inner, inner_dims);
        AssocWords sink(handle,
                        ops,
                        alloc,
                        key_width,
                        key_signed,
                        stride,
                        width,
                        z_off,
                        four_state,
                        narrow,
                        order.leaves(),
                        /*track=*/false);
        return read_words(sink, order, f, has_start, has_count, start, max_count, width, site, rt_diag_now());
    });
}
namespace {

// LRM §21.6: "If the prefix of one of the supplied plusargs matches all
// characters in the provided string" — `query` must be a prefix of the
// plusarg, and plusargs are searched in the order given.
const std::string* find_plusarg(std::string_view query) {
    for (const std::string& pa : g_plusargs) {
        if (pa.size() >= query.size() && std::string_view(pa).substr(0, query.size()) == query) {
            return &pa;
        }
    }
    return nullptr;
}

} // namespace

extern "C" int32_t rt_test_plusargs(const char* s, uint32_t len) {
    return find_plusarg(std::string_view(s, len)) != nullptr ? 1 : 0;
}

extern "C" int32_t
rt_value_plusargs(const char* prefix, uint32_t prefix_len, uint32_t conv, const rt_scan_arg* arg) {
    const std::string* pa = find_plusarg(std::string_view(prefix, prefix_len));
    if (pa == nullptr) {
        return 0;
    }
    const std::string_view rest = std::string_view(*pa).substr(prefix_len);
    const char             c    = static_cast<char>(conv);
    ScanField              field(plane_words(arg->width));
    if (c == 's') {
        field.text = rest;
    } else if (!rest.empty()) {
        // All of it has to be the number (LRM 21.6; docs/LRM_NOTES.md, notes 88 and 267).
        ScanSource src;
        src.buf     = reinterpret_cast<const uint8_t*>(rest.data());
        src.len     = rest.size();
        bool at_end = false;
        if (!read_number(src, c, /*maxw=*/0, arg, field, at_end) || src.pos != src.len) {
            field.set_unknown();
        }
    }
    store_field(*arg, c, field);
    return 1;
}

// -- DPI-C packed-vector marshalling (see Runtime.h) --

void rt_dpi_pack_logicvec(const uint32_t* must, const uint32_t* may, const uint32_t* z,
                          uint32_t nchunks, uint32_t* out) {
    for (uint32_t k = 0; k < nchunks; ++k) {
        out[2 * k]     = may[k] & ~z[k];   // aval: value-1 or X, but not Z
        out[2 * k + 1] = must[k] ^ may[k]; // bval: any unknown (X or Z)
    }
}

void rt_dpi_unpack_logicvec(const uint32_t* in, uint32_t nchunks, uint32_t* must, uint32_t* may,
                            uint32_t* z) {
    for (uint32_t k = 0; k < nchunks; ++k) {
        const uint32_t aval = in[2 * k];
        const uint32_t bval = in[2 * k + 1];
        must[k] = aval & ~bval;
        may[k]  = aval | bval;
        z[k]    = bval & ~aval;
    }
}

void* rt_dpi_oa_alloc(uint64_t bytes) {
    void* const p = std::calloc(1, bytes != 0 ? bytes : 1);
    if (p == nullptr) {
        alloc_fatal(nullptr, rt_diag_now(), "out of memory for the C copy of a DPI open array");
    }
    return p;
}

void rt_dpi_oa_free(void* p) {
    std::free(p);
}

uint32_t rt_dpi_oa_differs(const void* a, const void* b, uint64_t bytes) {
    if (bytes == 0 || a == nullptr || b == nullptr) {
        return 0;
    }
    return std::memcmp(a, b, bytes) != 0 ? 1 : 0;
}

void rt_dpi_oa_reverse_copy(void*       dst,
                            uint32_t    dst_stride,
                            const void* src,
                            uint32_t    src_stride,
                            uint32_t    n,
                            uint32_t    elem_bytes) {
    auto*       d = static_cast<char*>(dst);
    const auto* s = static_cast<const char*>(src);
    for (uint32_t k = 0; k < n; ++k) {
        std::memcpy(
          d + static_cast<size_t>(n - 1 - k) * dst_stride, s + static_cast<size_t>(k) * src_stride, elem_bytes);
    }
}

void* rt_dpi_oa_queue_pack(const rt_queue* q, uint32_t elem_bytes) {
    if (q == nullptr || q->len == 0) {
        return nullptr;
    }
    void* const buf = rt_dpi_oa_alloc(q->len * elem_bytes);
    sequence_of(q, elem_bytes).copy_bytes(static_cast<uint8_t*>(buf), 0, q->len);
    return buf;
}

void rt_dpi_oa_queue_unpack(rt_queue* q, const void* buf, uint32_t elem_bytes) {
    if (q == nullptr || q->len == 0 || buf == nullptr) {
        return;
    }
    const auto* src = static_cast<const uint8_t*>(buf);
    sequence_of(q, elem_bytes).runs(0, q->len, [&](uint8_t* dst, uint64_t count) {
        const size_t nbytes = static_cast<size_t>(count * elem_bytes);
        std::memcpy(dst, src, nbytes);
        src += nbytes;
    });
}

void rt_dpi_str_out(rt_string* dst, const char* p, const rt_alloc_site* site) {
    rt_string_assign_bytes(dst, p, p != nullptr ? std::strlen(p) : 0, site);
}
