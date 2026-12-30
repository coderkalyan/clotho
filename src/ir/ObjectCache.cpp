#include "ObjectCache.h"

#include <cstring>

#include <llvm/ADT/SmallString.h>
#include <llvm/ADT/StringExtras.h>
#include <llvm/Support/BLAKE3.h>
#include <llvm/Support/CachePruning.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/MemoryBuffer.h>
#include <llvm/Support/Path.h>
#include <llvm/Support/raw_ostream.h>

#if !defined(_WIN32)
#include <unistd.h>
#endif

namespace clotho::ir {

namespace fs = llvm::sys::fs;

namespace {

// llvm::pruneCache removes only files whose names begin with this.
constexpr llvm::StringLiteral kPrefix = "llvmcache-";

// What a file begins with: the digest of its key and object.
using Checksum = llvm::BLAKE3Result<32>;

Checksum checksum(const ObjectCache::Key& key, llvm::StringRef object) {
    llvm::BLAKE3 hash;
    hash.update(llvm::ArrayRef<uint8_t>(key));
    hash.update(object);
    return hash.final<32>();
}

} // namespace

llvm::Expected<ObjectCache> ObjectCache::open(std::string dir, uint64_t max_bytes) {
    const auto refused = [&](const std::string& why) {
        return llvm::createStringError(llvm::inconvertibleErrorCode(), "'" + dir + "' " + why);
    };
    if (const std::error_code ec = fs::create_directories(dir, /*IgnoreExisting=*/true, fs::owner_all)) {
        return refused("cannot be created: " + ec.message());
    }
    fs::file_status status;
    if (const std::error_code ec = fs::status(dir, status)) {
        return refused("cannot be read: " + ec.message());
    }
    if (!fs::is_directory(status)) {
        return refused("is not a directory");
    }
#if !defined(_WIN32)
    // On Windows the user's profile, where the default directory is, is private.
    if (status.getUser() != geteuid()) {
        return refused("belongs to another user");
    }
    if ((status.permissions() & (fs::group_write | fs::others_write)) != 0) {
        return refused("can be written by other users");
    }
#endif
    return ObjectCache(std::move(dir), max_bytes);
}

std::string ObjectCache::path_of(const Key& key) const {
    llvm::SmallString<256> path(dir_);
    llvm::sys::path::append(path, kPrefix + llvm::toHex(key, /*LowerCase=*/true));
    return std::string(path);
}

std::optional<llvm::SmallVector<char, 0>> ObjectCache::find(const Key& key) const {
    auto file = fs::openNativeFileForRead(path_of(key), fs::OF_UpdateAtime);
    if (!file) {
        llvm::consumeError(file.takeError());
        return std::nullopt;
    }
#if !defined(_WIN32)
    // prune() goes by the time of last access. OF_UpdateAtime sets it only on Windows, and
    // other systems by themselves at most once a day.
    fs::setLastAccessAndModificationTime(*file, std::chrono::system_clock::now());
#endif
    const auto content = llvm::MemoryBuffer::getOpenFile(*file, dir_, /*FileSize=*/-1, /*RequiresNullTerminator=*/false);
    fs::closeFile(*file);
    if (!content || (*content)->getBufferSize() < sizeof(Checksum)) {
        return std::nullopt;
    }
    const llvm::StringRef object = (*content)->getBuffer().drop_front(sizeof(Checksum));
    const Checksum        sum    = checksum(key, object);
    if (std::memcmp((*content)->getBufferStart(), sum.data(), sum.size()) != 0) {
        return std::nullopt;
    }
    return llvm::SmallVector<char, 0>(object.begin(), object.end());
}

void ObjectCache::store(const Key& key, llvm::ArrayRef<char> object) const {
    llvm::SmallString<256> model(dir_);
    // A file that a killed process leaves behind is pruned like any other.
    llvm::sys::path::append(model, kPrefix + "new-%%%%%%%%%%%%");
    int                    fd = -1;
    llvm::SmallString<256> temporary;
    if (fs::createUniqueFile(model, fd, temporary, fs::OF_None, fs::owner_read | fs::owner_write)) {
        return;
    }
    const llvm::StringRef bytes(object.data(), object.size());
    const Checksum        sum = checksum(key, bytes);
    llvm::raw_fd_ostream  out(fd, /*shouldClose=*/true);
    out.write(reinterpret_cast<const char*>(sum.data()), sum.size());
    out << bytes;
    out.close();
    const bool written = !out.has_error();
    out.clear_error();
    // On Windows the rename fails while another process reads the same object, which is as good.
    if (!written || fs::rename(temporary, path_of(key))) {
        fs::remove(temporary);
    }
}

void ObjectCache::prune(std::chrono::seconds interval) const {
    llvm::CachePruningPolicy policy;
    policy.Interval     = interval;
    policy.Expiration   = std::chrono::seconds(0); // Never by age alone.
    policy.MaxSizeBytes = max_bytes_;
    llvm::consumeError(llvm::pruneCache(dir_, policy).takeError());
}

} // namespace clotho::ir
