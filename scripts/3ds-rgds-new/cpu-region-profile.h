// SPDX-License-Identifier: 0BSD
#pragma once

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

#include "dynarmic/interface/A32/config.h"
#include "dynarmic/ir/location_descriptor.h"

namespace Dynarmic::Backend::Arm64 {

// A profile selects regions. Every selected region is rebuilt by the normal IR
// pipeline under the current address space and has its usual invalidation rules.
class RgdsRegionProfile {
    using Descriptor = IR::LocationDescriptor;

    struct Entry {
        u32 end{};
        u64 fingerprint{};
        u64 hits{};
    };

    using Entries = std::map<u64, Entry>;
    static constexpr auto Magic = "RGDS ARM11 REGION PROFILE 1\n";
    static constexpr size_t MaxEntries = 4096;
    static constexpr u64 MinHits = 4;
    static constexpr u32 PageMask = (u32{1} << A32::UserConfig::PAGE_BITS) - 1;

    static bool IsCodeSpan(u64 location, u32 end) {
        constexpr u32 max_span = 512;
        const auto begin = static_cast<u32>(location);
        return begin < end && end - begin <= max_span &&
               (begin & ~PageMask) == ((end - 1) & ~PageMask);
    }

    struct Store {
        std::string path;
        bool recording;
        Entries entries;
        std::mutex mutex;

        Store(const char* path_, bool recording_) : path(path_), recording(recording_) {
            if (recording) {
                return;
            }
            if (auto* input = std::fopen(path.c_str(), "r")) {
                char line[96];
                if (std::fgets(line, sizeof(line), input) && std::string_view(line) == Magic) {
                    for (size_t i = 0; i < MaxEntries && std::fgets(line, sizeof(line), input); ++i) {
                        unsigned long long location, fingerprint, hits;
                        unsigned end;
                        if (std::sscanf(line, "%16llx %8x %16llx %20llu", &location, &end,
                                        &fingerprint, &hits) == 4 && IsCodeSpan(location, end)) {
                            entries.try_emplace(location, Entry{end, fingerprint, hits});
                        }
                    }
                }
                std::fclose(input);
            }
            std::fprintf(stderr, "RGDS CPU PROFILE mode=use loaded=%zu\n", entries.size());
        }

        ~Store() {
            if (!recording || entries.empty()) {
                return;
            }
            auto temporary = path + ".XXXXXX";
            const int fd = mkstemp(temporary.data());
            if (fd == -1) {
                std::fprintf(stderr, "RGDS CPU PROFILE mode=record write_error=1\n");
                return;
            }
            bool complete = false;
            size_t written = 0;
            if (auto* output = fdopen(fd, "w")) {
                std::vector<Entries::const_iterator> ranked;
                for (auto entry = entries.cbegin(); entry != entries.cend(); ++entry) {
                    ranked.push_back(entry);
                }
                std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) {
                    return a->second.hits > b->second.hits;
                });
                std::fputs(Magic, output);
                for (const auto& entry : ranked) {
                    if (written == MaxEntries || entry->second.hits < MinHits) {
                        break;
                    }
                    std::fprintf(output, "%016llx %08x %016llx %llu\n",
                                 static_cast<unsigned long long>(entry->first), entry->second.end,
                                 static_cast<unsigned long long>(entry->second.fingerprint),
                                 static_cast<unsigned long long>(entry->second.hits));
                    ++written;
                }
                const bool valid = std::ferror(output) == 0;
                complete = std::fclose(output) == 0 && valid && written > 0 &&
                           std::rename(temporary.c_str(), path.c_str()) == 0;
            } else {
                close(fd);
            }
            if (!complete) {
                std::remove(temporary.c_str());
            }
            std::fprintf(stderr, "RGDS CPU PROFILE mode=record written=%zu\n", complete ? written : 0);
        }
    };

public:
    static std::unique_ptr<RgdsRegionProfile> Create(const A32::UserConfig& config) {
        const char* mode = std::getenv("RGDS_CPU_REGION_PROFILE");
        const char* path = std::getenv("RGDS_CPU_REGION_PROFILE_PATH");
        if (!mode || !path || !*path) {
            return {};
        }
        const auto action = std::string_view(mode);
        if (action != "use" && action != "record") {
            return {};
        }
        static const auto storage = std::make_shared<Store>(path, action == "record");
        return std::make_unique<RgdsRegionProfile>(config, storage);
    }

    RgdsRegionProfile(const A32::UserConfig& config_, std::shared_ptr<Store> storage_)
        : config(config_), storage(std::move(storage_)) {}

    ~RgdsRegionProfile() {
        if (!storage->recording) {
            std::fprintf(stderr, "RGDS CPU PROFILE mode=use matched=%zu invalid=%zu\n", matched, invalid);
            return;
        }
        const auto lock = std::scoped_lock(storage->mutex);
        for (const auto& [description, entry] : observed) {
            if (entry.hits < MinHits) {
                continue;
            }
            if (const auto previous = storage->entries.find(description);
                previous != storage->entries.end()) {
                if (previous->second.fingerprint == entry.fingerprint && previous->second.end == entry.end) {
                    previous->second.hits += entry.hits;
                }
            } else if (storage->entries.size() < MaxEntries) {
                storage->entries.emplace(description, entry);
            }
        }
    }

    bool CanBuild(Descriptor location) {
        if (storage->recording) {
            return true;
        }
        const auto previous = storage->entries.find(location.Value());
        if (previous == storage->entries.end()) {
            return false;
        }
        if (Hash(location, previous->second.end) != previous->second.fingerprint) {
            ++invalid;
            return false;
        }
        return true;
    }

    bool Accept(Descriptor location, u32 end) {
        if (storage->recording) {
            return true;
        }
        const auto previous = storage->entries.find(location.Value());
        if (previous == storage->entries.end() || previous->second.end != end) {
            ++invalid;
            return false;
        }
        ++matched;
        return true;
    }

    u64* Record(Descriptor location, u32 end) {
        if (!storage->recording) {
            return nullptr;
        }
        const auto hash = Hash(location, end);
        if (!hash) {
            return nullptr;
        }
        if (const auto existing = observed.find(location.Value()); existing != observed.end()) {
            const auto& entry = existing->second;
            return entry.end == end && entry.fingerprint == *hash ? &existing->second.hits : nullptr;
        }
        if (observed.size() >= MaxEntries) {
            return nullptr;
        }
        return &observed.try_emplace(location.Value(), Entry{end, *hash, 0}).first->second.hits;
    }

private:
    std::optional<u64> Hash(Descriptor location, u32 end) const {
        if (!IsCodeSpan(location.Value(), end)) {
            return std::nullopt;
        }
        const auto begin = static_cast<u32>(location.Value());
        if (config.page_table && !(*config.page_table)[begin >> A32::UserConfig::PAGE_BITS]) {
            return std::nullopt;
        }
        u64 hash = 14695981039346656037ULL;
        for (u64 address = begin & ~u32{3}; address < end; address += 4) {
            const auto word = config.callbacks->MemoryReadCode(static_cast<u32>(address));
            if (!word) {
                return std::nullopt;
            }
            for (unsigned offset = 0; offset < 4; ++offset) {
                if (address + offset >= begin && address + offset < end) {
                    hash ^= static_cast<uint8_t>(*word >> (8 * offset));
                    hash *= 1099511628211ULL;
                }
            }
        }
        return hash;
    }

    const A32::UserConfig& config;
    std::shared_ptr<Store> storage;
    Entries observed;
    size_t matched{};
    size_t invalid{};
};

} // namespace Dynarmic::Backend::Arm64
