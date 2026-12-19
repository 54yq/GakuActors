#pragma once
#include "PmxPreviewStream.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <thread>

namespace GakuActors::pmx_preview::sos_stream {

using Byte = unsigned char;
using Clock = std::chrono::steady_clock;
using Digest = std::array<Byte, 32>;
inline constexpr size_t HeaderBytes = 76, EntryBytes = 48;
static_assert(std::endian::native == std::endian::little);
static_assert(sizeof(std::streamoff) >= 8 && sizeof(size_t) >= 8);

inline void Require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

class Bytes {
    std::span<const Byte> remaining_;
public:
    explicit Bytes(std::span<const Byte> raw) : remaining_(raw) {}
    auto Take(size_t n) {
        Require(n <= remaining_.size(), "metadata truncated");
        auto item = remaining_.first(n);
        remaining_ = remaining_.subspan(n);
        return item;
    }
    template<class T> T Value() {
        T value{};
        const auto source = Take(sizeof(value));
        std::memcpy(&value, source.data(), source.size());
        return value;
    }
    template<class T> void Fill(std::vector<T>& out, size_t count) {
        Require(count <= remaining_.size() / sizeof(T), "metadata vector truncated");
        const auto source = Take(count * sizeof(T));
        out.resize(count);
        if (count) std::memcpy(out.data(), source.data(), source.size());
    }
    bool Empty() const { return remaining_.empty(); }
};

class Sha256 {
    BCRYPT_ALG_HANDLE provider_{};
public:
    Sha256() {
        Require(BCryptOpenAlgorithmProvider(&provider_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0,
            "cannot open SHA-256 provider");
    }
    ~Sha256() { BCryptCloseAlgorithmProvider(provider_, 0); }
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;

    Digest Of(std::span<const Byte> data) const {
        Require(data.size() <= (std::numeric_limits<ULONG>::max)(), "SHA input too large");
        Digest output{};
        Require(BCryptHash(provider_, nullptr, 0, const_cast<Byte*>(data.data()),
            static_cast<ULONG>(data.size()), output.data(), static_cast<ULONG>(output.size())) >= 0,
            "SHA-256 failed");
        return output;
    }
};

inline void ReadAt(std::ifstream& file, uint64_t offset, std::span<Byte> bytes) {
    Require(offset <= static_cast<uint64_t>((std::numeric_limits<std::streamoff>::max)()) &&
        bytes.size() <= static_cast<size_t>((std::numeric_limits<std::streamsize>::max)()), "read extent overflow");
    file.seekg(static_cast<std::streamoff>(offset));
    Require(bool(file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))),
        "short file read");
}

// Bounded raw LZ4 block decoding for YYB4SOS1. A block carries neither a frame header nor a size prefix.
inline void DecodeLz4(std::span<const Byte> source, std::span<Byte> target) {
    size_t in = 0, out = 0;
    const auto length = [&](size_t initial, size_t limit) {
        size_t n = initial;
        Require(n <= limit, "LZ4 length overflow");
        if (initial == 15) {
            Byte extension;
            do {
                Require(in < source.size(), "LZ4 length truncated");
                extension = source[in++];
                Require(extension <= limit - n, "LZ4 extended length overflow");
                n += extension;
            } while (extension == 255);
        }
        return n;
    };
    while (in < source.size()) {
        const Byte token = source[in++];
        const size_t literals = length(token >> 4, target.size() - out);
        Require(literals <= source.size() - in, "LZ4 literals truncated");
        std::memcpy(target.data() + out, source.data() + in, literals);
        out += literals;
        in += literals;
        if (in == source.size()) break;
        Require(source.size() - in >= 2 && target.size() - out >= 4, "LZ4 match truncated");
        const size_t offset = size_t(source[in]) + (size_t(source[in + 1]) << 8);
        in += 2;
        Require(offset && offset <= out, "LZ4 invalid match distance");
        const size_t count = 4 + length(token & 15, target.size() - out - 4);
        size_t copied = (std::min)(count, offset);
        std::memcpy(target.data() + out, target.data() + out - offset, copied);
        while (copied < count) {
            const auto piece = (std::min)(copied, count - copied);
            std::memcpy(target.data() + out + copied, target.data() + out, piece);
            copied += piece;
        }
        out += count;
    }
    Require(out == target.size(), "LZ4 decoded length mismatch");
}

inline std::span<Byte> Buffer(auto& data) {
    return {reinterpret_cast<Byte*>(data.data()), data.size() * sizeof(data[0])};
}

inline void RestoreWords(std::span<const Byte> input, std::span<Byte> output, size_t rowBytes) {
    if (input.empty()) return;
    Require(rowBytes >= 4 && (rowBytes % 4) == 0 && input.size() == output.size() && (input.size() % rowBytes) == 0,
        "invalid word-shuffle buffer geometry");
    const size_t words = input.size() / 4, rowWords = rowBytes / 4;
    for (size_t row = 0; row < words; row += rowWords) {
        for (size_t col = 0; col < rowWords; ++col) {
            const size_t i = row + col;
            uint32_t word = uint32_t(input[i]) | (uint32_t(input[words + i]) << 8) |
                (uint32_t(input[2 * words + i]) << 16) | (uint32_t(input[3 * words + i]) << 24);
            if (row) {
                uint32_t previous;
                std::memcpy(&previous, output.data() + (i - rowWords) * 4, 4);
                word ^= previous;
            }
            std::memcpy(output.data() + i * 4, &word, 4);
        }
    }
}

struct Entry {
    uint64_t offset{};
    uint32_t compressed{}, raw{};
    Digest hash{};
    bool operator==(const Entry&) const = default;
};

struct Block {
    std::vector<Position> pos;
    std::vector<PreviewUv> uv;
};

struct ArchiveDimensions {
    uint32_t width{}, frames{}, blocks{}, vertices{}, channels{};
    size_t posRow{}, uvRow{}, maxLaneBytes{}, maxEncodedBytes{};
};

using DecodeHook = std::function<void(std::stop_token, uint32_t, uint32_t, std::span<Byte>)>;

inline PreviewStream ParseAppearance(std::span<const Byte> data, uint32_t expectedFrames) {
    Bytes bytes(data);
    const auto magic = bytes.Take(8);
    Require(std::memcmp(magic.data(), "ARPMX003", 8) == 0, "static appearance format mismatch");
    const auto vertices = bytes.Value<uint32_t>();
    const auto indices = bytes.Value<uint32_t>();
    const auto frames = bytes.Value<uint32_t>();
    const auto fps = bytes.Value<uint32_t>();
    const auto materials = bytes.Value<uint32_t>();
    const auto textures = bytes.Value<uint32_t>();
    Require(vertices >= 3 && vertices <= PreviewStream::MaxVertices &&
        indices >= 3 && (indices % 3) == 0 &&
        frames == expectedFrames && fps == PreviewStream::FramesPerSecond &&
        materials >= 1 && materials <= 512 && textures <= 256,
        "static appearance dimensions mismatch");
    PreviewStream appearance;
    appearance.vertexCount = vertices;
    appearance.frameCount = frames;
    bytes.Fill(appearance.triangles, indices);
    bytes.Fill(appearance.uvs, vertices);
    bytes.Fill(appearance.materials, materials);
    for (const auto index : appearance.triangles)
        Require(index >= 0 && index < int32_t(vertices), "invalid triangle index");
    for (const auto uv : appearance.uvs)
        Require(std::isfinite(uv.u) && std::isfinite(uv.v), "invalid static UV");
    uint64_t covered = 0;
    for (const auto& material : appearance.materials) {
        Require(material.indexCount && material.indexCount % 3 == 0 && material.textureIndex >= -1 &&
            material.textureIndex < int32_t(textures) &&
            !(material.flags & ~(PreviewMaterial::DoubleSided | PreviewMaterial::TextureAlpha)) &&
            std::all_of(material.diffuse.begin(), material.diffuse.end(),
                [](float value) { return std::isfinite(value); }), "invalid material");
        covered += material.indexCount;
    }
    Require(covered == indices, "material groups do not cover triangles");
    appearance.textures.resize(textures);
    uint64_t pixels = 0;
    for (auto& texture : appearance.textures) {
        const auto length = bytes.Value<uint32_t>();
        bytes.Fill(texture.encoded, length);
        Require(texture.ReadExtent() && texture.width <= 8192 && texture.height <= 8192, "invalid texture");
        pixels += uint64_t(texture.width) * texture.height;
        Require(pixels <= 96ull * 1024 * 1024, "texture pixel budget exceeded");
    }
    const auto channels = bytes.Value<uint32_t>();
    Require(channels <= vertices, "unsupported dynamic UV layout");
    bytes.Fill(appearance.animatedUvIndices, channels);
    uint32_t previous = 0;
    for (size_t i = 0; i < channels; ++i) {
        const auto item = appearance.animatedUvIndices[i];
        Require(item < vertices && (i == 0 || item > previous), "invalid dynamic UV index");
        previous = item;
    }
    Require(bytes.Empty(), "trailing appearance bytes");
    return appearance;
}

struct ArchiveLayout {
    uint64_t size{}, crossingOffset{}, nextOffset{};
    uint32_t crossingFrame{}, nextFrame{};
};

class Archive {
    std::ifstream file_;
    Sha256 sha_;
    std::vector<std::array<Entry, 2>> entries_;
    std::vector<Byte> compressed_, shuffled_;

public:
    PreviewStream appearance;
    ArchiveLayout layout;
    ArchiveDimensions dims;

    explicit Archive(const std::filesystem::path& path) : file_(path, std::ios::binary | std::ios::ate) {
        const auto length = file_.tellg();
        Require(length >= std::streamoff(HeaderBytes), "archive header truncated");
        layout.size = static_cast<uint64_t>(length);
        std::array<Byte, HeaderBytes> header{};
        ReadAt(file_, 0, header);
        Bytes fields(header);
        Require(std::memcmp(fields.Take(8).data(), "YYB4SOS1", 8) == 0, "archive magic mismatch");
        const auto version = fields.Value<uint32_t>(), width = fields.Value<uint32_t>();
        const auto fps = fields.Value<uint32_t>(), frames = fields.Value<uint32_t>(), count = fields.Value<uint32_t>();
        const auto staticBytes = fields.Value<uint64_t>(), directoryOffset = fields.Value<uint64_t>();
        const auto staticHash = fields.Value<Digest>();
        Require(version == 1 && width >= 1 && width <= 64 && fps == PreviewStream::FramesPerSecond &&
            frames >= 2 && frames <= 1'000'000 &&
            count == (uint64_t(frames) + width - 1) / width, "unsupported archive version or dimensions");
        const uint64_t directoryBytes = static_cast<uint64_t>(count) * 2 * EntryBytes;
        Require(staticBytes > 0 && staticBytes <= (64ull << 20) &&
            directoryOffset >= HeaderBytes + staticBytes && directoryOffset <= layout.size &&
            layout.size - directoryOffset == directoryBytes + sizeof(Digest), "archive extent mismatch");

        std::vector<Byte> staticBlob(static_cast<size_t>(staticBytes));
        ReadAt(file_, HeaderBytes, staticBlob);
        Require(sha_.Of(staticBlob) == staticHash, "static SHA mismatch");
        appearance = ParseAppearance(staticBlob, frames);

        dims.width = width;
        dims.frames = frames;
        dims.blocks = count;
        dims.vertices = appearance.vertexCount;
        dims.channels = static_cast<uint32_t>(appearance.animatedUvIndices.size());
        dims.posRow = static_cast<size_t>(dims.vertices) * sizeof(Position);
        dims.uvRow = static_cast<size_t>(dims.channels) * sizeof(PreviewUv);
        dims.maxLaneBytes = static_cast<size_t>(dims.width) * (std::max)(dims.posRow, dims.uvRow);
        dims.maxEncodedBytes = dims.maxLaneBytes + dims.maxLaneBytes / 255 + 16;

        std::vector<Byte> index(static_cast<size_t>(directoryBytes));
        Digest indexHash{};
        ReadAt(file_, directoryOffset, index);
        ReadAt(file_, directoryOffset + directoryBytes, indexHash);
        Require(sha_.Of(index) == indexHash, "directory SHA mismatch");

        entries_.resize(count);
        struct Range { Entry entry; uint32_t lane; };
        std::vector<Range> ranges;
        ranges.reserve(static_cast<size_t>(count) * 2);
        Bytes directory(index);
        for (uint32_t block = 0; block < count; ++block) {
            const uint32_t rows = (std::min)(dims.width, dims.frames - block * dims.width);
            for (uint32_t lane = 0; lane < 2; ++lane) {
                Entry entry{directory.Value<uint64_t>(), directory.Value<uint32_t>(),
                    directory.Value<uint32_t>(), directory.Value<Digest>()};
                const size_t rowSize = lane == 0 ? dims.posRow : dims.uvRow;
                const uint64_t raw = static_cast<uint64_t>(rows) * rowSize;
                if (raw == 0) {
                    Require(entry.raw == 0 && entry.compressed == 0 && entry.offset == HeaderBytes + staticBytes ||
                        (entry.raw == 0 && entry.compressed == 0 && entry.offset >= HeaderBytes + staticBytes && entry.offset <= directoryOffset),
                        "invalid empty encoded lane extent");
                } else {
                    Require(entry.raw == raw && entry.compressed && entry.compressed <= raw + raw / 255 + 16 &&
                        entry.offset >= HeaderBytes + staticBytes && entry.offset < directoryOffset &&
                        entry.compressed <= directoryOffset - entry.offset, "invalid encoded lane extent");
                }
                entries_[block][lane] = entry;
                if (entry.compressed > 0) ranges.push_back({entry, lane});
                constexpr uint64_t boundary = 1ull << 32;
                if (entry.offset < boundary && entry.offset + entry.compressed > boundary) {
                    layout.crossingOffset = entry.offset;
                    layout.crossingFrame = block * dims.width;
                }
                if (entry.offset >= boundary && (!layout.nextOffset || entry.offset < layout.nextOffset)) {
                    layout.nextOffset = entry.offset;
                    layout.nextFrame = block * dims.width;
                }
            }
        }
        std::sort(ranges.begin(), ranges.end(), [](const Range& a, const Range& b) {
            return a.entry.offset < b.entry.offset;
        });
        uint64_t end = HeaderBytes + staticBytes;
        const Range* previous = nullptr;
        for (const auto& range : ranges) {
            if (previous && range.entry.offset == previous->entry.offset) {
                Require(range.entry == previous->entry && range.lane == previous->lane, "invalid shared extent");
                continue;
            }
            Require(range.entry.offset == end, "gap or overlap in encoded lanes");
            end += range.entry.compressed;
            previous = &range;
        }
        Require(end == directoryOffset, "encoded lanes do not reach directory");
    }

    void Load(uint32_t index, Block& target, const PreviewStream* metadata,
        std::stop_token stop, const DecodeHook& hook) {
        Require(index < dims.blocks && !stop.stop_requested(), "stopped or invalid block");
        const size_t frames = (std::min)(dims.width, dims.frames - index * dims.width);
        target.pos.resize(frames * dims.vertices);
        target.uv.resize(frames * dims.channels);
        for (uint32_t lane = 0; lane < 2; ++lane) {
            const auto& entry = entries_[index][lane];
            if (entry.raw == 0) {
                const auto raw = lane == 0 ? Buffer(target.pos) : Buffer(target.uv);
                Require(sha_.Of(raw) == entry.hash, "empty dynamic lane SHA mismatch");
                continue;
            }
            if (compressed_.capacity() == 0) compressed_.reserve(dims.maxEncodedBytes);
            if (shuffled_.capacity() == 0) shuffled_.reserve(dims.maxLaneBytes);
            compressed_.resize(entry.compressed);
            shuffled_.resize(entry.raw);
            ReadAt(file_, entry.offset, compressed_);
            if (hook) hook(stop, index, lane, compressed_);
            Require(!stop.stop_requested(), "decode canceled");
            DecodeLz4(compressed_, shuffled_);
            const auto raw = lane == 0 ? Buffer(target.pos) : Buffer(target.uv);
            RestoreWords(shuffled_, raw, lane == 0 ? dims.posRow : dims.uvRow);
            Require(sha_.Of(raw) == entry.hash, "dynamic lane SHA mismatch");
        }
        const auto coordinate = [](float value) { return std::isfinite(value) && std::abs(value) <= 1000.0f; };
        for (const auto value : target.pos)
            Require(coordinate(value.x) && coordinate(value.y) && coordinate(value.z), "invalid dynamic position");
        for (const auto value : target.uv)
            Require(std::isfinite(value.u) && std::isfinite(value.v), "invalid dynamic UV");
        if (index == 0) {
            for (size_t i = 0; i < dims.channels; ++i) {
                const auto expected = metadata->uvs[metadata->animatedUvIndices[i]];
                Require(expected.u == target.uv[i].u && expected.v == target.uv[i].v, "first UV does not match static UV");
            }
        }
    }
};

enum class Status { Pending, Ready, Timeout, Canceled, Stale, Failed };
struct Ticket {
    uint64_t reader{}, serial{};
    bool operator==(const Ticket&) const = default;
};

struct Request {
    Ticket ticket;
    uint32_t first{}, second{};
    Clock::time_point deadline;
};

struct SampleBuffers {
    std::span<Position> positions;
    std::span<PreviewUv> sparseUvs;
};

struct CacheStats {
    size_t cachedBlocks{}, peakLiveDecodedBytes{};
    uint64_t decodedBlocks{};
};

class Reader {
    using Shared = std::shared_ptr<const Block>;
    struct Slot {
        uint32_t key{};
        Shared block;
        uint64_t used{};
    };
    struct Window {
        Shared first, second;
        explicit operator bool() const { return first && second; }
    };
    struct Counters {
        std::atomic<size_t> live{}, peak{};
        std::atomic<uint64_t> decoded{};
    };

    inline static std::atomic<uint64_t> instances_{};
    const uint64_t instance_ = ++instances_;
    const std::thread::id owner_ = std::this_thread::get_id();
    std::mutex mutex_;
    std::condition_variable wake_;
    std::array<Slot, 2> cache_{};
    std::optional<Request> request_;
    std::optional<uint32_t> prefetch_;
    uint64_t serial_{}, access_{};
    Status current_ = Status::Pending;
    Window ready_;
    std::optional<PreviewStream> appearance_;
    ArchiveLayout layout_;
    ArchiveDimensions dims_;
    bool queued_{}, closed_{};
    std::string error_;
    std::shared_ptr<Counters> counts_ = std::make_shared<Counters>();
    std::atomic<bool> finished_{};
    std::jthread thread_;

    void Owner() const { Require(owner_ == std::this_thread::get_id(), "frame API requires the owner thread"); }

    Shared Cached(uint32_t key) {
        for (auto& item : cache_)
            if (item.block && item.key == key) {
                item.used = ++access_;
                return item.block;
            }
        return {};
    }

    void Remember(uint32_t key, const Shared& block) {
        if (Cached(key)) return;
        auto& place = cache_[0].used <= cache_[1].used ? cache_[0] : cache_[1];
        place = {key, block, ++access_};
    }

    void Expire() {
        if (request_ && (current_ == Status::Pending || current_ == Status::Ready) &&
            Clock::now() >= request_->deadline) {
            current_ = Status::Timeout;
            ready_ = {};
            queued_ = false;
        }
    }

    Shared Load(Archive& archive, uint32_t index, std::stop_token stop, const DecodeHook& hook) {
        const size_t bytes = (std::min)(dims_.width, dims_.frames - index * dims_.width) * (dims_.posRow + dims_.uvRow);
        const auto counts = counts_;
        std::unique_ptr<Block> allocated = std::make_unique<Block>();
        auto* raw = allocated.release();
        const auto live = counts->live.fetch_add(bytes) + bytes;
        auto peak = counts->peak.load();
        while (live > peak && !counts->peak.compare_exchange_weak(peak, live)) {}
        std::shared_ptr<Block> block(raw, [counts, bytes](Block* item) {
            delete item;
            counts->live.fetch_sub(bytes);
        });
        archive.Load(index, *block, &*appearance_, stop, hook);
        ++counts->decoded;
        return block;
    }

    void Worker(const std::filesystem::path& path, std::stop_token stop, const DecodeHook& hook) {
        try {
            Archive archive(path);
            {
                std::scoped_lock lock(mutex_);
                if (closed_) return;
                appearance_.emplace(std::move(archive.appearance));
                layout_ = archive.layout;
                dims_ = archive.dims;
            }
            while (!stop.stop_requested()) {
                std::optional<Request> demand;
                uint32_t a{}, b{};
                Window pair;
                uint64_t prefetchSerial{};
                {
                    std::unique_lock lock(mutex_);
                    wake_.wait(lock, [&] { return closed_ || queued_ || prefetch_.has_value(); });
                    if (closed_) return;
                    Expire();
                    if (queued_) {
                        demand = request_;
                        queued_ = false;
                        a = demand->first / dims_.width;
                        b = demand->second / dims_.width;
                    } else if (prefetch_) {
                        a = b = *prefetch_;
                        prefetch_.reset();
                        prefetchSerial = serial_;
                    } else {
                        continue;
                    }
                    pair.first = Cached(a);
                    pair.second = a == b ? pair.first : Cached(b);
                }
                std::string failed;
                try {
                    if (!pair.first) pair.first = Load(archive, a, stop, hook);
                    if (a == b) pair.second = pair.first;
                    if (!pair.second) {
                        std::scoped_lock lock(mutex_);
                        Expire();
                        if (closed_ || !request_ || request_->ticket != demand->ticket ||
                            current_ != Status::Pending) continue;
                    }
                    if (!pair.second) pair.second = Load(archive, b, stop, hook);
                } catch (const std::exception& ex) {
                    failed = ex.what();
                }
                {
                    std::scoped_lock lock(mutex_);
                    if (closed_) return;
                    Expire();
                    if (demand) {
                        if (!request_ || request_->ticket != demand->ticket || current_ != Status::Pending)
                            continue;
                        if (!failed.empty()) {
                            current_ = Status::Failed;
                            error_ = std::move(failed);
                            continue;
                        }
                        Remember(a, pair.first);
                        Remember(b, pair.second);
                        ready_ = std::move(pair);
                        current_ = Status::Ready;
                    } else if (failed.empty() && (prefetchSerial == serial_ ||
                        (request_ && (current_ == Status::Pending || current_ == Status::Ready) &&
                            (a == request_->first / dims_.width || a == request_->second / dims_.width ||
                                a == request_->first / dims_.width + 1)))) {
                        Remember(a, pair.first);
                    }
                }
            }
        } catch (const std::exception& ex) {
            std::scoped_lock lock(mutex_);
            error_ = ex.what();
            current_ = Status::Failed;
        }
    }

public:
    explicit Reader(std::filesystem::path path, DecodeHook hook = {})
        : thread_([this, path = std::move(path), hook = std::move(hook)](std::stop_token stop) {
            Worker(path, stop, hook);
            finished_.store(true, std::memory_order_release);
        }) {}
    Reader(const Reader&) = delete;
    Reader& operator=(const Reader&) = delete;
    ~Reader() { Stop(); Join(); }

    const PreviewStream* Appearance() {
        Owner();
        std::scoped_lock lock(mutex_);
        return !closed_ && appearance_ ? &*appearance_ : nullptr;
    }

    ArchiveLayout Layout() {
        Owner();
        std::scoped_lock lock(mutex_);
        return layout_;
    }

    ArchiveDimensions Dimensions() {
        Owner();
        std::scoped_lock lock(mutex_);
        return dims_;
    }

    std::string Error() {
        Owner();
        std::scoped_lock lock(mutex_);
        return error_;
    }

    Ticket Seek(PreviewSampleTime time, Clock::time_point deadline) {
        Owner();
        std::scoped_lock lock(mutex_);
        Require(!closed_ && appearance_.has_value(), "archive is not open");
        Require(time.first < dims_.frames && time.second >= time.first &&
            time.second < dims_.frames && time.second - time.first <= 1, "invalid sample pair");
        const Ticket ticket{instance_, ++serial_};
        request_ = Request{ticket, time.first, time.second, deadline};
        const auto a = time.first / dims_.width, b = time.second / dims_.width;
        if (prefetch_ && *prefetch_ != a && *prefetch_ != b && *prefetch_ != a + 1) prefetch_.reset();
        error_.clear();
        ready_ = {Cached(a), Cached(b)};
        current_ = ready_ ? Status::Ready : Status::Pending;
        queued_ = current_ == Status::Pending;
        Expire();
        if (queued_) wake_.notify_one();
        return ticket;
    }

    void Prefetch(uint32_t frame) {
        Owner();
        std::scoped_lock lock(mutex_);
        if (closed_ || !appearance_) return;
        Require(frame < dims_.frames, "invalid prefetch frame");
        const auto block = frame / dims_.width;
        if (Cached(block)) return;
        prefetch_ = block;
        wake_.notify_one();
    }

    void Cancel(Ticket ticket) {
        Owner();
        std::scoped_lock lock(mutex_);
        if (request_ && request_->ticket == ticket) {
            ++serial_;
            ready_ = {};
            queued_ = false;
            prefetch_.reset();
            current_ = Status::Canceled;
        }
    }

    Status Poll(Ticket ticket) {
        Owner();
        std::scoped_lock lock(mutex_);
        if (!request_ || ticket != request_->ticket) return Status::Stale;
        Expire();
        return current_;
    }

    Status TrySample(Ticket ticket, PreviewSampleTime time, SampleBuffers out) {
        Owner();
        Window pair;
        ArchiveDimensions dims;
        {
            std::scoped_lock lock(mutex_);
            dims = dims_;
            if (!request_ || ticket != request_->ticket) return Status::Stale;
            Require(out.positions.size() == dims.vertices && out.sparseUvs.size() == dims.channels &&
                std::isfinite(time.alpha) && time.alpha >= 0 && time.alpha <= 1, "invalid sample output");
            Require(time.first == request_->first && time.second == request_->second, "ticket frame mismatch");
            Expire();
            if (current_ != Status::Ready) return current_;
            pair = ready_;
        }
        const auto posA = pair.first->pos.data() + (time.first % dims.width) * dims.vertices;
        const auto posB = pair.second->pos.data() + (time.second % dims.width) * dims.vertices;
        for (size_t i = 0; i < dims.vertices; ++i)
            out.positions[i] = {std::lerp(posA[i].x, posB[i].x, time.alpha),
                std::lerp(posA[i].y, posB[i].y, time.alpha), std::lerp(posA[i].z, posB[i].z, time.alpha)};
        if (dims.channels > 0) {
            const auto uvA = pair.first->uv.data() + (time.first % dims.width) * dims.channels;
            const auto uvB = pair.second->uv.data() + (time.second % dims.width) * dims.channels;
            for (size_t i = 0; i < dims.channels; ++i)
                out.sparseUvs[i] = {std::lerp(uvA[i].u, uvB[i].u, time.alpha), std::lerp(uvA[i].v, uvB[i].v, time.alpha)};
        }
        return Status::Ready;
    }

    CacheStats Stats() {
        Owner();
        std::scoped_lock lock(mutex_);
        return {size_t(bool(cache_[0].block)) + size_t(bool(cache_[1].block)),
            counts_->peak.load(), counts_->decoded.load()};
    }

    bool Finished() const { return finished_.load(std::memory_order_acquire); }

    size_t LiveDecodedBytes() const { return counts_->live.load(); }

    // Detach invalidates immediately. Join belongs to teardown, never to a sampling tick.
    void Stop() {
        {
            std::scoped_lock lock(mutex_);
            closed_ = true;
            ++serial_;
            ready_ = {};
            cache_ = {};
            queued_ = false;
            prefetch_.reset();
            current_ = Status::Canceled;
        }
        thread_.request_stop();
        wake_.notify_one();
    }

    void Join() {
        if (thread_.joinable()) thread_.join();
        std::scoped_lock lock(mutex_);
        if (closed_) appearance_.reset();
    }
};

}
