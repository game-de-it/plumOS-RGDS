// SPDX-License-Identifier: 0BSD
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <fcntl.h>
#include <link.h>
#include <sys/auxv.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mcl/stdint.hpp>

#include "dynarmic/backend/arm64/emit_arm64.h"
#include "dynarmic/frontend/A32/translate/translate_callbacks.h"
#include "dynarmic/interface/A32/config.h"

namespace Dynarmic::Backend::Arm64::RgdsNative {

// A trusted private cache of *unlinked* AArch64 bodies. Only symbolic prelude
// and guest-location references survive a process restart. The executable's
// GNU build ID and the current translation options are part of its identity.
static_assert(std::endian::native == std::endian::little);
constexpr std::string_view Magic = "RGDSNAT1";
constexpr size_t MaxFile = 64 * 1024 * 1024;
constexpr size_t MaxEntries = 120'000;
constexpr size_t MaxWords = 1024;
constexpr size_t MaxCode = 64 * 1024;
constexpr size_t MaxRelocations = 4096;
constexpr u32 Nop = 0xd503201f;
constexpr u32 Brk = 0xd4200000;
constexpr u64 HashSeed = 14695981039346656037ULL;

inline u64 Hash(std::span<const std::byte> bytes, u64 hash = HashSeed) {
    for (std::byte value : bytes) {
        hash ^= std::to_integer<u8>(value);
        hash *= 1099511628211ULL;
    }
    return hash;
}

struct GuestWord {
    u32 address;
    u32 value;
};

class CodeReads final : public A32::TranslateCallbacks {
public:
    explicit CodeReads(A32::TranslateCallbacks& source_) : source(source_) {}

    std::optional<u32> MemoryReadCode(u32 address) override {
        const auto result = source.MemoryReadCode(address);
        if (!result || words.size() == MaxWords) {
            complete = false;
        } else if (complete && (words.empty() || words.back().address != address)) {
            words.push_back({address, *result});
        }
        return result;
    }

    bool PreCodeReadHook(bool thumb, u32 pc, A32::IREmitter& ir) override {
        return source.PreCodeReadHook(thumb, pc, ir);
    }

    void PreCodeTranslationHook(bool thumb, u32 pc, A32::IREmitter& ir) override {
        source.PreCodeTranslationHook(thumb, pc, ir);
    }

    u64 GetTicksForCode(bool thumb, u32 pc, u32 instruction) override {
        return source.GetTicksForCode(thumb, pc, instruction);
    }

    void Reset() {
        words.clear();
        complete = true;
    }

    A32::TranslateCallbacks& source;
    std::vector<GuestWord> words;
    bool complete = true;
};

class Fd {
public:
    explicit Fd(int fd_) : fd(fd_) {}
    ~Fd() { if (fd >= 0) close(fd); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    explicit operator bool() const { return fd >= 0; }
    int Get() const { return fd; }
private:
    int fd;
};

inline bool ReadAll(int fd, std::span<std::byte> bytes) {
    while (!bytes.empty()) {
        const ssize_t result = read(fd, bytes.data(), bytes.size());
        if (result == -1 && errno == EINTR) continue;
        if (result <= 0) return false;
        bytes = bytes.subspan(static_cast<size_t>(result));
    }
    return true;
}

inline bool WriteAll(int fd, std::span<const std::byte> bytes) {
    while (!bytes.empty()) {
        const ssize_t result = write(fd, bytes.data(), bytes.size());
        if (result == -1 && errno == EINTR) continue;
        if (result <= 0) return false;
        bytes = bytes.subspan(static_cast<size_t>(result));
    }
    return true;
}

template<typename T>
inline void Push(std::vector<std::byte>& bytes, T value) {
    const auto raw = std::as_bytes(std::span{&value, 1});
    bytes.insert(bytes.end(), raw.begin(), raw.end());
}

template<typename T>
inline T Read(std::span<const std::byte> bytes, size_t offset) {
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

inline std::vector<std::byte> BuildId() {
    std::vector<std::byte> result;
    dl_iterate_phdr([](dl_phdr_info* image, size_t, void* output) {
        if (image->dlpi_name && *image->dlpi_name) return 0;
        auto& id = *static_cast<std::vector<std::byte>*>(output);
        for (size_t i = 0; i < image->dlpi_phnum; ++i) {
            const auto& header = image->dlpi_phdr[i];
            if (header.p_type != PT_NOTE || header.p_filesz > 64 * 1024) continue;
            std::span note(reinterpret_cast<const std::byte*>(image->dlpi_addr + header.p_vaddr),
                           static_cast<size_t>(header.p_filesz));
            while (note.size() >= sizeof(Elf64_Nhdr)) {
                const auto fields = Read<Elf64_Nhdr>(note, 0);
                note = note.subspan(sizeof(fields));
                const size_t name = (static_cast<size_t>(fields.n_namesz) + 3) & ~size_t{3};
                const size_t desc = (static_cast<size_t>(fields.n_descsz) + 3) & ~size_t{3};
                if (name > note.size() || desc > note.size() - name) break;
                if (fields.n_type == NT_GNU_BUILD_ID && fields.n_namesz == 4 &&
                    fields.n_descsz >= 16 && fields.n_descsz <= 64 &&
                    std::memcmp(note.data(), "GNU", 4) == 0) {
                    id.assign(note.begin() + name, note.begin() + name + fields.n_descsz);
                    return 1;
                }
                note = note.subspan(name + desc);
            }
        }
        return 1;
    }, &result);
    return result;
}

struct Key {
    u64 abi;
    u64 guest;
    bool operator==(const Key&) const = default;
};

struct KeyHash {
    size_t operator()(const Key& key) const {
        return std::hash<u64>{}(std::rotl(key.abi, 21) ^ key.guest);
    }
};

enum class RelocKind : u32 { Prelude, GuestBranch, GuestAddress };

struct WireReloc {
    u32 offset;
    RelocKind kind;
    u64 value;
};

struct Entry {
    static constexpr size_t HeaderBytes = 32;
    static constexpr size_t WordBytes = 8;
    static constexpr size_t RelocBytes = 16;
    Key key;
    u32 end;
    u32 word_count;
    u32 reloc_count;
    std::span<const std::byte> words;
    std::span<const std::byte> relocs;
    std::span<const std::byte> code;

    GuestWord Word(size_t i) const {
        return {Read<u32>(words, i * WordBytes), Read<u32>(words, i * WordBytes + 4)};
    }

    WireReloc Reloc(size_t i) const {
        const auto base = i * RelocBytes;
        return {Read<u32>(relocs, base), static_cast<RelocKind>(Read<u32>(relocs, base + 4)),
                Read<u64>(relocs, base + 8)};
    }

    size_t Size() const { return HeaderBytes + words.size() + relocs.size() + code.size(); }

    static std::optional<Entry> Parse(std::span<const std::byte> bytes) {
        if (bytes.size() < HeaderBytes) return {};
        const Key key{Read<u64>(bytes, 0), Read<u64>(bytes, 8)};
        const u32 end = Read<u32>(bytes, 16);
        const u32 words = Read<u32>(bytes, 20);
        const u32 relocs = Read<u32>(bytes, 24);
        const u32 code = Read<u32>(bytes, 28);
        const auto pc = static_cast<u32>(key.guest);
        if (end <= pc || words == 0 || words > MaxWords || relocs > MaxRelocations ||
            code == 0 || code > MaxCode || (code & 3) || end - pc > MaxWords * WordBytes) return {};
        const size_t words_end = HeaderBytes + words * WordBytes;
        const size_t relocs_end = words_end + relocs * RelocBytes;
        if (relocs_end + code > bytes.size()) return {};
        return Entry{key, end, words, relocs, bytes.subspan(HeaderBytes, words * WordBytes),
                     bytes.subspan(words_end, relocs * RelocBytes), bytes.subspan(relocs_end, code)};
    }

    bool Validate() const {
        const auto pc = static_cast<u32>(key.guest);
        u32 previous = pc & ~u32{3};
        for (size_t i = 0; i < word_count; ++i) {
            const auto word = Word(i);
            if ((word.address & 3) || (i == 0 ? word.address != previous : word.address <= previous) ||
                static_cast<u64>(word.address) > static_cast<u64>(end) + 4) return false;
            previous = word.address;
        }

        size_t previous_end = 0;
        for (size_t i = 0; i < reloc_count; ++i) {
            const auto reloc = Reloc(i);
            const size_t width = reloc.kind == RelocKind::GuestAddress ? 8 : 4;
            if ((reloc.offset & 3) || reloc.offset < previous_end || width > code.size() ||
                reloc.offset > code.size() - width) return false;
            previous_end = reloc.offset + width;
            switch (reloc.kind) {
            case RelocKind::Prelude:
                if (reloc.value > static_cast<u64>(LinkTarget::GetTicksRemaining)) return false;
                switch (static_cast<LinkTarget>(reloc.value)) {
                case LinkTarget::ReadMemory128:
                case LinkTarget::WrappedReadMemory128:
                case LinkTarget::ExclusiveReadMemory128:
                case LinkTarget::WriteMemory128:
                case LinkTarget::WrappedWriteMemory128:
                case LinkTarget::ExclusiveWriteMemory128:
                case LinkTarget::InstructionCacheOperationRaised:
                case LinkTarget::DataCacheOperationRaised:
                case LinkTarget::GetCNTPCT:
                    return false;
                default:
                    break;
                }
                break;
            case RelocKind::GuestBranch:
            case RelocKind::GuestAddress:
                break;
            default:
                return false;
            }
            if (reloc.kind == RelocKind::GuestAddress) {
                if (Read<u32>(code, reloc.offset) != Brk || Read<u32>(code, reloc.offset + 4) != Nop) return false;
            } else if (Read<u32>(code, reloc.offset) != Nop) {
                return false;
            }
        }
        return true;
    }
};

class Store {
public:
    Store(std::string_view path, bool record_) : recording(record_), id(BuildId()) {
        const auto split = path.rfind('/');
        if (split == std::string_view::npos || id.empty()) return;
        const std::string parent(path.substr(0, split == 0 ? 1 : split));
        name = path.substr(split + 1);
        if (name.empty() || name == "." || name == ".." || name.size() > 192) return;
        auto dir = std::make_unique<Fd>(open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        struct stat attributes{};
        if (!*dir || fstat(dir->Get(), &attributes) || attributes.st_uid != geteuid() ||
            (attributes.st_mode & (S_IWGRP | S_IWOTH))) return;
        directory = std::move(dir);
        if (!recording) Load();
    }

    ~Store() {
        if (!recording) return;
        const bool ok = directory && !entries.empty() && Save();
        std::fprintf(stderr, "RGDS CPU NATIVE CACHE mode=record written=%zu bytes=%zu\n",
                     ok ? entries.size() : 0, ok ? payload.size() : 0);
    }

    bool Open() const { return directory && (recording || !entries.empty()); }

    std::optional<Entry> Find(Key key, const A32::UserConfig& conf, bool fast, bool& known) const {
        const auto range = entries.equal_range(key);
        known = range.first != range.second;
        const auto* page_table = fast && conf.rgds_native_cache_plain_page_table &&
                                 !conf.absolute_offset_page_table && !conf.page_table_pointer_mask_bits
            ? conf.page_table : nullptr;
        constexpr auto page_mask = (u32{1} << A32::UserConfig::PAGE_BITS) - 1;
        for (auto it = range.first; it != range.second; ++it) {
            const auto entry = Entry::Parse(std::span(payload).subspan(it->second));
            bool equal = true;
            u32 last_page = ~u32{0};
            const u8* page_pointer = nullptr;
            for (size_t i = 0; i < entry->word_count; ++i) {
                const auto word = entry->Word(i);
                if (page_table) {
                    const auto page = word.address >> A32::UserConfig::PAGE_BITS;
                    if (page != last_page) {
                        last_page = page;
                        page_pointer = (*page_table)[page];
                    }
                    // Entry::Validate checked 4-byte alignment. A pointer here
                    // denotes the same ordinary RAM read Azahar's callback uses.
                    if (page_pointer) {
                        u32 value;
                        std::memcpy(&value, page_pointer + (word.address & page_mask), sizeof(value));
                        if (value != word.value) {
                            equal = false;
                            break;
                        }
                        continue;
                    }
                    // Special pages retain the original callback and its effects.
                    last_page = ~u32{0};
                }
                if (conf.callbacks->MemoryReadCode(word.address) != word.value) {
                    equal = false;
                    break;
                }
            }
            if (equal) return entry;
        }
        return {};
    }

    bool Add(Key key, u32 end, std::span<const GuestWord> words, const EmittedBlockInfo& info) {
        if (entries.size() >= MaxEntries || words.empty() || words.size() > MaxWords ||
            info.size == 0 || info.size > MaxCode || info.relocations.size() > MaxRelocations ||
            info.block_relocations.size() > MaxRelocations) return false;

        const auto range = entries.equal_range(key);
        for (auto it = range.first; it != range.second; ++it) {
            const auto past = Entry::Parse(std::span(payload).subspan(it->second));
            if (past->end == end && past->word_count == words.size() &&
                std::memcmp(past->words.data(), words.data(), words.size_bytes()) == 0) return false;
        }

        std::vector<WireReloc> relocs;
        relocs.reserve(info.relocations.size() + info.block_relocations.size());
        for (const auto& reloc : info.relocations) {
            relocs.push_back({static_cast<u32>(reloc.code_offset), RelocKind::Prelude,
                              static_cast<u64>(reloc.target)});
        }
        for (const auto& [target, members] : info.block_relocations) {
            for (const auto& reloc : members) {
                if (relocs.size() == MaxRelocations) return false;
                const auto kind = reloc.type == BlockRelocationType::Branch ? RelocKind::GuestBranch : RelocKind::GuestAddress;
                relocs.push_back({static_cast<u32>(reloc.code_offset), kind, target.Value()});
            }
        }
        std::sort(relocs.begin(), relocs.end(), [](const auto& a, const auto& b) { return a.offset < b.offset; });
        const size_t length = Entry::HeaderBytes + words.size() * Entry::WordBytes +
                              relocs.size() * Entry::RelocBytes + info.size;
        if (length > MaxFile - 128 - payload.size()) return false;

        const size_t offset = payload.size();
        Push(payload, key.abi);
        Push(payload, key.guest);
        Push(payload, end);
        Push(payload, static_cast<u32>(words.size()));
        Push(payload, static_cast<u32>(relocs.size()));
        Push(payload, static_cast<u32>(info.size));
        for (const auto& word : words) {
            Push(payload, word.address);
            Push(payload, word.value);
        }
        for (const auto& reloc : relocs) {
            Push(payload, reloc.offset);
            Push(payload, static_cast<u32>(reloc.kind));
            Push(payload, reloc.value);
        }
        payload.insert(payload.end(), info.entry_point, info.entry_point + info.size);
        const auto entry = Entry::Parse(std::span(payload).subspan(offset));
        if (!entry || !entry->Validate()) {
            payload.resize(offset);
            return false;
        }
        entries.emplace(key, offset);
        return true;
    }

    bool recording;
    std::mutex writer_mutex;

private:
    static constexpr size_t HeaderBytes = 8 + 4 + 4 + 8;

    void Load() {
        Fd input(openat(directory->Get(), name.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC));
        struct stat attr{};
        std::array<std::byte, HeaderBytes> header;
        if (!input || fstat(input.Get(), &attr) || !S_ISREG(attr.st_mode) ||
            attr.st_uid != geteuid() || (attr.st_mode & 0777) != 0600 ||
            attr.st_size <= static_cast<off_t>(HeaderBytes + id.size()) ||
            attr.st_size > static_cast<off_t>(MaxFile) || !ReadAll(input.Get(), header) ||
            std::memcmp(header.data(), Magic.data(), Magic.size()) != 0) return;
        const u32 id_size = Read<u32>(header, 8);
        const u32 count = Read<u32>(header, 12);
        if (id_size != id.size() || !count || count > MaxEntries) return;
        std::array<std::byte, 64> file_id;
        if (!ReadAll(input.Get(), std::span(file_id).first(id_size)) ||
            !std::equal(id.begin(), id.end(), file_id.begin())) return;

        payload.resize(static_cast<size_t>(attr.st_size) - HeaderBytes - id_size);
        if (!ReadAll(input.Get(), payload) || Hash(payload) != Read<u64>(header, 16)) {
            payload.clear();
            return;
        }
        size_t cursor = 0;
        for (u32 i = 0; i < count; ++i) {
            const auto entry = Entry::Parse(std::span(payload).subspan(cursor));
            if (!entry || !entry->Validate()) break;
            entries.emplace(entry->key, cursor);
            cursor += entry->Size();
        }
        if (entries.size() != count || cursor != payload.size()) {
            entries.clear();
            payload.clear();
            return;
        }
        std::fprintf(stderr, "RGDS CPU NATIVE CACHE mode=use loaded=%zu bytes=%zu\n", entries.size(), payload.size());
    }

    bool Save() const {
        std::vector<std::byte> header;
        const auto magic = std::as_bytes(std::span{Magic.data(), Magic.size()});
        header.insert(header.end(), magic.begin(), magic.end());
        Push(header, static_cast<u32>(id.size()));
        Push(header, static_cast<u32>(entries.size()));
        Push(header, Hash(payload));
        const auto temporary = name + ".tmp." + std::to_string(getpid());
        Fd output(openat(directory->Get(), temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600));
        if (!output) return false;
        if (!WriteAll(output.Get(), header) || !WriteAll(output.Get(), id) || !WriteAll(output.Get(), payload) ||
            fsync(output.Get()) != 0 || renameat(directory->Get(), temporary.c_str(), directory->Get(), name.c_str()) != 0) {
            unlinkat(directory->Get(), temporary.c_str(), 0);
            return false;
        }
        return true;
    }

    std::vector<std::byte> id;
    std::string name;
    std::unique_ptr<Fd> directory;
    std::vector<std::byte> payload;
    std::unordered_multimap<Key, size_t, KeyHash> entries;
};

inline u64 Config(const A32::UserConfig& conf) {
    const auto options = std::to_array<u64>({
        static_cast<u64>(conf.arch_version), static_cast<u64>(conf.optimizations),
        conf.unsafe_optimizations, conf.page_table != nullptr, conf.absolute_offset_page_table,
        static_cast<u64>(conf.page_table_pointer_mask_bits), conf.detect_misaligned_access_via_page_table,
        conf.only_detect_misalignment_via_page_table_on_page_boundary, conf.check_halt_on_memory_access,
        conf.enable_cycle_counting, conf.always_little_endian, conf.hook_isb, conf.hook_hint_instructions,
        conf.define_unpredictable_behaviour, conf.wall_clock_cntpct, conf.global_monitor != nullptr,
        getauxval(AT_HWCAP), getauxval(AT_HWCAP2),
    });
    return Hash(std::as_bytes(std::span(options)));
}

class Cache {
public:
    static std::unique_ptr<Cache> Create(const A32::UserConfig& conf) {
        const char* mode = std::getenv("RGDS_CPU_NATIVE_CACHE");
        const char* path = std::getenv("RGDS_CPU_NATIVE_CACHE_PATH");
        const auto enabled = [](const char* name) {
            const char* value = std::getenv(name);
            return value && std::string_view(value) == "1";
        };
        if (!conf.rgds_native_cache || conf.fastmem_pointer || conf.very_verbose_debugging_output ||
            enabled("RGDS_CPU_REGION") || enabled("RGDS_CPU_POLL_STATS") ||
            !mode || !path || !*path) return {};
        const auto operation = std::string_view(mode);
        if (operation != "record" && operation != "use") return {};
        static const auto store = std::make_shared<Store>(path, operation == "record");
        if (!store->Open()) return {};
        return std::make_unique<Cache>(conf, store, enabled("RGDS_CPU_NATIVE_CACHE_FAST"));
    }

    Cache(const A32::UserConfig& conf_, std::shared_ptr<Store> store_, bool fast_)
        : conf(conf_), store(std::move(store_)), abi(Config(conf)), reads(*conf.callbacks), fast(fast_) {}

    ~Cache() { Report(true); }

    bool Recording() const { return store->recording; }
    bool Fast() const { return fast; }

    A32::TranslateCallbacks* BeginTranslation(bool step) {
        if (!Recording() || step) return conf.callbacks;
        reads.Reset();
        return &reads;
    }

    void Record(IR::LocationDescriptor descriptor, u32 end, const EmittedBlockInfo& info) {
        if (!Recording() || !reads.complete) return;
        if (info.rgds_unshareable || !info.fastmem_patch_info.empty()) {
            ++rejected;
            return;
        }
        for (const auto& word : reads.words) {
            if (conf.callbacks->MemoryReadCode(word.address) != word.value) return;
        }
        const auto lock = std::scoped_lock(store->writer_mutex);
        if (store->Add({abi, descriptor.Value()}, end, reads.words, info)) {
            ++saved;
        }
    }

    std::optional<Entry> Find(IR::LocationDescriptor descriptor) {
        bool known = false;
        const auto entry = store->Find({abi, descriptor.Value()}, conf, fast, known);
        if (entry) {
            ++hits;
            bytes += entry->code.size();
        } else {
            ++misses;
            invalid += known;
        }
        Report(false);
        return entry;
    }

private:
    void Report(bool force) {
        if (Recording()) {
            if (force) {
                std::fprintf(stderr, "RGDS CPU NATIVE CACHE mode=record cpu=%zu space=%p saved=%zu rejected=%zu\n",
                             conf.processor_id, static_cast<void*>(this), saved, rejected);
            }
            return;
        }
        if (!force && (hits + misses) % 128 != 1) return;
        const auto now = std::chrono::steady_clock::now();
        if (!force && now - last_report < std::chrono::milliseconds(250)) return;
        last_report = now;
        const auto stamp = std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count();
        std::fprintf(stderr, "RGDS CPU NATIVE CACHE mode=use ts_ns=%" PRId64
                             " cpu=%zu space=%p hits=%zu misses=%zu invalid=%zu bytes=%zu\n",
                     static_cast<int64_t>(stamp), conf.processor_id, static_cast<void*>(this), hits, misses, invalid, bytes);
    }

    const A32::UserConfig& conf;
    std::shared_ptr<Store> store;
    u64 abi;
    CodeReads reads;
    bool fast;
    std::chrono::steady_clock::time_point last_report{};
    size_t hits{}, misses{}, invalid{}, bytes{}, saved{}, rejected{};
};

}  // namespace Dynarmic::Backend::Arm64::RgdsNative
