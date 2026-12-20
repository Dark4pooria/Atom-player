// Layout, little endian:
//   "ATOMPAY1" | u32 index size | SHA-256 of the index | index | chunks
//   index: u32 chunk size | u32 file count | files | u32 chunk count | u32 packed size of each chunk
//   file:  u64 size | SHA-256 | u16 name length | UTF-16 name
// The files form one stream that is cut into chunks, so small files compress together.
// 8 MB chunks: 0.4 MB larger than 16 MB chunks for the mpv engine, but half the memory and twice the progress steps.
#include "setup/payload_index.h"
#include <windows.h>
#include <bcrypt.h>
#include <compressapi.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <memory>
#include <thread>

namespace atom::setup {
namespace {

constexpr char kMagic[8] = {'A', 'T', 'O', 'M', 'P', 'A', 'Y', '1'};
constexpr size_t kFrontSize = sizeof kMagic + sizeof(uint32_t) + sizeof(Sha256);
constexpr uint32_t kChunkSize = 8u << 20, kMaxChunkSize = 64u << 20;
constexpr uint32_t kMaxFiles = 10'000;
constexpr uint64_t kMaxTotal = 2ull << 30;

class Hasher {
public:
    Hasher() { if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h_, nullptr, 0, nullptr, 0, BCRYPT_HASH_REUSABLE_FLAG) < 0) h_ = nullptr; }
    ~Hasher() { if (h_) BCryptDestroyHash(h_); }
    Hasher(const Hasher&) = delete;
    Hasher& operator=(const Hasher&) = delete;
    void add(std::span<const uint8_t> data) {
        ok_ = ok_ && h_ && BCryptHashData(h_, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0) >= 0;
    }
    std::optional<Sha256> finish() {                       // ready for the next file afterwards
        Sha256 hash;
        const bool ok = ok_ && h_ && BCryptFinishHash(h_, hash.data(), static_cast<ULONG>(hash.size()), 0) >= 0;
        return ok ? std::optional(hash) : std::nullopt;
    }
private:
    BCRYPT_HASH_HANDLE h_ = nullptr;
    bool ok_ = true;
};

std::optional<Sha256> hashOf(std::span<const uint8_t> data) {
    Hasher hasher;
    hasher.add(data);
    return hasher.finish();
}

struct CloseLzms {
    using pointer = COMPRESSOR_HANDLE;
    void operator()(COMPRESSOR_HANDLE h) const { CloseCompressor(h); }
};
struct CloseUnlzms {
    using pointer = DECOMPRESSOR_HANDLE;
    void operator()(DECOMPRESSOR_HANDLE h) const { CloseDecompressor(h); }
};
using Compressor = std::unique_ptr<void, CloseLzms>;
using Decompressor = std::unique_ptr<void, CloseUnlzms>;

Compressor makeCompressor(DWORD blockSize) {
    COMPRESSOR_HANDLE h = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &h)) return nullptr;
    Compressor compressor(h);
    if (!SetCompressorInformation(h, COMPRESS_INFORMATION_CLASS_BLOCK_SIZE, &blockSize, sizeof blockSize)) return nullptr;
    return compressor;
}

Decompressor makeDecompressor() {
    DECOMPRESSOR_HANDLE h = nullptr;
    return Decompressor(CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &h) ? h : nullptr);
}

class Reader {
public:
    explicit Reader(std::span<const uint8_t> data) : rest_(data) {}
    bool ok() const { return ok_; }
    std::span<const uint8_t> rest() const { return rest_; }
    std::span<const uint8_t> bytes(size_t count) {
        if (count > rest_.size()) { ok_ = false; rest_ = {}; return {}; }
        const auto taken = rest_.first(count);
        rest_ = rest_.subspan(count);
        return taken;
    }
    template <class T> T value() {
        T v{};
        if (const auto b = bytes(sizeof v); !b.empty()) std::memcpy(&v, b.data(), sizeof v);
        return v;
    }
private:
    std::span<const uint8_t> rest_;
    bool ok_ = true;
};

template <class T> void append(std::vector<uint8_t>& out, const T* data, size_t count) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(data);
    out.insert(out.end(), bytes, bytes + count * sizeof(T));
}
template <class T> void append(std::vector<uint8_t>& out, const T& value) { append(out, &value, 1); }

// No file twice, and no name that is a file here and a folder there.
bool namesAgree(const std::vector<PayloadIndex::Entry>& files) {
    std::vector<std::wstring> names;
    for (const auto& file : files) names.push_back(file.path);
    const auto less = [](const std::wstring& a, const std::wstring& b) {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    };
    std::sort(names.begin(), names.end(), less);
    if (std::adjacent_find(names.begin(), names.end(), [](auto& a, auto& b) { return samePath(a, b); }) != names.end()) return false;
    return std::none_of(names.begin(), names.end(), [&](const std::wstring& name) {
        for (std::wstring folder = parentFolder(name); !folder.empty(); folder = parentFolder(folder))
            if (std::binary_search(names.begin(), names.end(), folder, less)) return true;
        return false;
    });
}

bool writeAll(HANDLE file, std::span<const uint8_t> data) {
    DWORD written = 0;
    return WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) && written == data.size();
}

std::vector<std::vector<uint8_t>> compressChunks(std::span<const uint8_t> stream) {       // empty on failure
    std::vector<std::vector<uint8_t>> packed((stream.size() + kChunkSize - 1) / kChunkSize);
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    const auto work = [&] {
        const Compressor compressor = makeCompressor(kChunkSize);
        if (!compressor) failed = true;
        for (size_t i; !failed && (i = next++) < packed.size();) {
            const auto chunk = stream.subspan(i * kChunkSize, std::min<size_t>(kChunkSize, stream.size() - i * kChunkSize));
            std::vector<uint8_t>& out = packed[i];
            out.resize(chunk.size());
            SIZE_T size = 0;
            if (Compress(compressor.get(), chunk.data(), chunk.size(), out.data(), out.size(), &size) && size < chunk.size()) out.resize(size);
            else out.assign(chunk.begin(), chunk.end());                                    // does not get smaller: stored
        }
    };
    const size_t workers = std::min<size_t>({packed.size(), std::max(1u, std::thread::hardware_concurrency()), 8});
    std::vector<std::jthread> threads;
    for (size_t i = 0; i < workers; ++i) threads.emplace_back(work);
    threads.clear();
    if (failed) packed.clear();
    return packed;
}

}  // namespace

std::optional<PayloadIndex> readPayloadIndex(std::span<const uint8_t> payload) {
    Reader front(payload);
    const auto magic = front.bytes(sizeof kMagic);
    if (magic.empty() || std::memcmp(magic.data(), kMagic, sizeof kMagic) != 0) return std::nullopt;
    const auto indexSize = front.value<uint32_t>();
    const auto indexHash = front.value<Sha256>();
    const auto indexBytes = front.bytes(indexSize);
    if (!front.ok() || hashOf(indexBytes) != indexHash) return std::nullopt;

    PayloadIndex index;
    Reader in(indexBytes);
    index.chunkSize = in.value<uint32_t>();
    const auto fileCount = in.value<uint32_t>();
    if (index.chunkSize == 0 || index.chunkSize > kMaxChunkSize || fileCount == 0 || fileCount > kMaxFiles) return std::nullopt;
    for (uint32_t i = 0; i < fileCount && in.ok(); ++i) {
        PayloadIndex::Entry file;
        file.size = in.value<uint64_t>();
        file.hash = in.value<Sha256>();
        const auto name = in.bytes(in.value<uint16_t>() * sizeof(wchar_t));
        file.path.resize(name.size() / sizeof(wchar_t));
        if (!name.empty()) std::memcpy(file.path.data(), name.data(), name.size());
        if (!in.ok() || file.size > kMaxTotal || !isSafeRelativePath(file.path)) return std::nullopt;
        index.totalSize += file.size;
        if (index.totalSize > kMaxTotal) return std::nullopt;
        index.files.push_back(std::move(file));
    }
    const auto chunkCount = in.value<uint32_t>();
    if (!in.ok() || chunkCount != (index.totalSize + index.chunkSize - 1) / index.chunkSize) return std::nullopt;
    for (uint32_t i = 0; i < chunkCount && front.ok() && in.ok(); ++i) {
        const auto packedSize = in.value<uint32_t>();
        const uint64_t unpackedSize = std::min<uint64_t>(index.chunkSize, index.totalSize - uint64_t{i} * index.chunkSize);
        if (packedSize == 0 || packedSize > unpackedSize) return std::nullopt;
        index.chunks.push_back(front.bytes(packedSize));
    }
    const bool complete = in.ok() && in.rest().empty() && front.ok() && front.rest().empty();
    return complete && namesAgree(index.files) ? std::optional(std::move(index)) : std::nullopt;
}

std::vector<PayloadFile> listPayload(std::span<const uint8_t> payload) {
    std::vector<PayloadFile> files;
    if (const auto index = readPayloadIndex(payload))
        for (const auto& file : index->files) files.push_back({file.path, file.size});
    return files;
}

bool stagePayload(const PayloadIndex& index, FileTransaction& files, const std::function<bool(double, const std::wstring&)>& progress,
                  std::wstring& error) {
    static constexpr wchar_t kDamaged[] = L"The installer is damaged. Download it again.";
    const Decompressor decompressor = makeDecompressor();
    if (!decompressor) { error = L"Windows could not start unpacking. " + systemMessage(GetLastError()); return false; }
    std::vector<uint8_t> unpacked(static_cast<size_t>(std::min<uint64_t>(index.chunkSize, index.totalSize)));
    std::span<const uint8_t> ready;                        // unpacked, not written yet
    Hasher hasher;
    size_t nextChunk = 0;
    uint64_t done = 0;

    for (const auto& entry : index.files) {
        const auto report = [&] {
            if (!progress || progress(index.totalSize ? static_cast<double>(done) / index.totalSize : 1.0, entry.path)) return true;
            error = L"Cancelled.";
            return false;
        };
        const HANDLE file = files.stage(entry.path, error);
        if (!file) return false;
        for (uint64_t left = entry.size; left > 0;) {
            if (ready.empty()) {
                if (!report()) return false;
                const auto packed = index.chunks[nextChunk];
                const auto size = static_cast<size_t>(std::min<uint64_t>(index.chunkSize, index.totalSize - uint64_t{nextChunk} * index.chunkSize));
                ++nextChunk;
                if (packed.size() == size) {
                    ready = packed;                        // stored
                } else {
                    SIZE_T written = 0;
                    if (!Decompress(decompressor.get(), packed.data(), packed.size(), unpacked.data(), size, &written) || written != size) {
                        error = kDamaged;
                        return false;
                    }
                    ready = std::span(unpacked).first(size);
                }
            }
            const auto part = ready.first(static_cast<size_t>(std::min<uint64_t>(left, ready.size())));
            hasher.add(part);
            if (!writeAll(file, part)) {
                error = L"Atom Player cannot write " + entry.path + L". " + systemMessage(GetLastError());
                return false;
            }
            ready = ready.subspan(part.size());
            left -= part.size();
            done += part.size();
        }
        if (hasher.finish() != entry.hash) { error = kDamaged; return false; }
        if (!FlushFileBuffers(file)) {               // a power cut right after an update must not leave an empty engine
            error = L"Atom Player cannot write " + entry.path + L". " + systemMessage(GetLastError());
            return false;
        }
        if (!report()) return false;
    }
    return true;
}

bool extractPayload(std::span<const uint8_t> payload, const std::wstring& target,
                    const std::function<bool(double, const std::wstring& file)>& progress, std::wstring& error) {
    const auto index = readPayloadIndex(payload);
    if (!index) { error = L"The installer is damaged. Download it again."; return false; }
    FileTransaction files(target);
    if (!stagePayload(*index, files, progress, error) || !files.placeStaged(error)) return false;
    files.commit();
    return true;
}

bool writePayload(const std::wstring& sourceFolder, const std::wstring& outFile, std::string& error) {
    namespace fs = std::filesystem;
    std::vector<std::wstring> names;
    std::error_code failure;
    for (fs::recursive_directory_iterator it(sourceFolder, failure), end; !failure && it != end; it.increment(failure))
        if (it->is_regular_file()) names.push_back(fs::relative(it->path(), sourceFolder).wstring());
    if (failure) { error = "Cannot read the source folder: " + failure.message(); return false; }
    if (names.empty() || names.size() > kMaxFiles) { error = "The source folder needs between 1 and 10000 files"; return false; }
    std::sort(names.begin(), names.end());                 // the same folder always gives the same payload

    std::vector<uint8_t> stream, index;
    append(index, kChunkSize);
    append(index, static_cast<uint32_t>(names.size()));
    for (const std::wstring& name : names) {
        const std::u8string fileName = fs::path(name).filename().u8string();
        const std::string shown(fileName.begin(), fileName.end());
        const auto content = readFile(joinPath(sourceFolder, name));
        const auto hash = content ? hashOf(*content) : std::nullopt;
        if (!isSafeRelativePath(name)) { error = "This file name cannot be packed: " + shown; return false; }
        if (!hash) { error = "Cannot read " + shown; return false; }
        append(index, static_cast<uint64_t>(content->size()));
        append(index, *hash);
        append(index, static_cast<uint16_t>(name.size()));
        append(index, name.data(), name.size());
        stream.insert(stream.end(), content->begin(), content->end());
    }
    if (stream.size() > kMaxTotal) { error = "The source folder is larger than 2 GB"; return false; }

    const auto chunks = compressChunks(stream);
    if (chunks.empty() && !stream.empty()) { error = "Windows could not compress the files"; return false; }
    append(index, static_cast<uint32_t>(chunks.size()));
    for (const auto& chunk : chunks) append(index, static_cast<uint32_t>(chunk.size()));

    std::vector<uint8_t> payload;
    append(payload, kMagic, sizeof kMagic);
    append(payload, static_cast<uint32_t>(index.size()));
    append(payload, *hashOf(index));
    append(payload, index.data(), index.size());
    for (const auto& chunk : chunks) append(payload, chunk.data(), chunk.size());
    if (!readPayloadIndex(payload)) { error = "The names in the source folder clash"; return false; }
    if (!writeFile(outFile, payload.data(), payload.size())) { error = "Cannot write the output file"; return false; }
    return true;
}

}  // namespace atom::setup
