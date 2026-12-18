#pragma once
#include "PmxSosArchive.hpp"

namespace GakuActors::pmx_preview::sos_stream {

inline bool HasHeader(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    std::array<char, 8> magic{};
    return bool(input.read(magic.data(), magic.size())) && std::memcmp(magic.data(), "YYB4SOS1", 8) == 0;
}

struct Stamp {
    PreviewSampleTime time;
    double elapsed;
};

// Only the owner thread sees staging buffers. Reader never calls Unity or the host.
class Source {
    Reader reader_;
    std::chrono::milliseconds timeout_;
    std::optional<Stamp> job_;
    Ticket ticket_{};
    bool waiting_{};
    std::optional<PreviewSampleTime> failed_;
    uint32_t prefetchedFrom_{UINT32_MAX};

    static bool SamePair(PreviewSampleTime a, PreviewSampleTime b) {
        return a.first == b.first && a.second == b.second;
    }

    void EnsureBuffers(const PreviewStream& app) {
        if (positions.size() != app.vertexCount) positions.resize(app.vertexCount);
        if (uvs.size() != app.animatedUvIndices.size()) uvs.resize(app.animatedUvIndices.size());
    }

    void Start(Stamp desired, Clock::time_point now) {
        ticket_ = reader_.Seek(desired.time, now + timeout_);
        job_ = desired;
        waiting_ = true;
    }

public:
    std::vector<Position> positions;
    std::vector<PreviewUv> uvs;

    explicit Source(const std::filesystem::path& path, DecodeHook hook = {},
        std::chrono::milliseconds timeout = std::chrono::seconds(2))
        : reader_(path, std::move(hook)), timeout_(timeout) {}

    const PreviewStream* Appearance() {
        const auto* app = reader_.Appearance();
        if (app) EnsureBuffers(*app);
        return app;
    }

    ArchiveDimensions Dimensions() { return reader_.Dimensions(); }
    std::string Error() { return reader_.Error(); }

    void CancelRequest() {
        if (job_) reader_.Cancel(ticket_);
        job_.reset();
        failed_.reset();
        waiting_ = false;
    }

    Status Stage(Stamp desired, Clock::time_point now, Stamp& decoded) {
        const auto* app = Appearance();
        if (!app) return Status::Pending;
        if (!waiting_) {
            if (failed_ && SamePair(*failed_, desired.time)) return Status::Failed;
            if (!job_ || !SamePair(job_->time, desired.time)) Start(desired, now);
            else job_ = desired;
        }
        const auto state = reader_.TrySample(ticket_, job_->time, {positions, uvs});
        if (state == Status::Pending) return state;
        waiting_ = false;
        if (state != Status::Ready) {
            failed_ = job_->time;
            job_.reset();
            return state;
        }
        failed_.reset();
        decoded = *job_;
        return Status::Ready;
    }

    void PrefetchAfter(Stamp stamp) {
        const auto dims = reader_.Dimensions();
        if (!dims.width || !dims.frames) return;
        const auto block = stamp.time.second / dims.width;
        if (block != prefetchedFrom_ && (block + 1) * dims.width < dims.frames) {
            prefetchedFrom_ = block;
            reader_.Prefetch((block + 1) * dims.width);
        }
    }

    void Stop() { reader_.Stop(); }
    void Join() { reader_.Join(); }
    bool Finished() const { return reader_.Finished(); }
};

}
