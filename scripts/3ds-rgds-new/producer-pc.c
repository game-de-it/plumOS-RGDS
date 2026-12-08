#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/perf_event.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

struct sample_totals {
    uint64_t samples;
    uint64_t lost;
};

static int parse_positive(const char* text, unsigned long long max, uint64_t* value) {
    char* end = NULL;
    if (text[0] < '0' || text[0] > '9')
        return -1;
    errno = 0;
    const unsigned long long parsed = strtoull(text, &end, 10);
    if (errno || *end || !parsed || parsed > max)
        return -1;
    *value = parsed;
    return 0;
}

static uint64_t now_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) {
        perror("clock_gettime");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)now.tv_sec * 1000000000 + (uint64_t)now.tv_nsec;
}

static void read_ring(void* output, const unsigned char* ring, size_t size,
                      uint64_t position, size_t count) {
    const size_t start = position & (size - 1);
    const size_t available = size - start;
    const size_t first = count < available ? count : available;
    memcpy(output, ring + start, first);
    memcpy((unsigned char*)output + first, ring, count - first);
}

static int drain(struct perf_event_mmap_page* meta, struct sample_totals* totals) {
    const unsigned char* ring = (const unsigned char*)meta + meta->data_offset;
    const size_t size = meta->data_size;
    const uint64_t head = __atomic_load_n(&meta->data_head, __ATOMIC_ACQUIRE);
    uint64_t tail = __atomic_load_n(&meta->data_tail, __ATOMIC_RELAXED);
    if (head - tail > size)
        return -1;
    while (tail < head) {
        struct perf_event_header header;
        if (head - tail < sizeof(header))
            return -1;
        read_ring(&header, ring, size, tail, sizeof(header));
        if (header.size < sizeof(header) || header.size > head - tail)
            return -1;
        if (header.type == PERF_RECORD_SAMPLE) {
            struct {
                uint64_t ip;
                uint64_t time;
            } sample;
            if (header.size < sizeof(header) + sizeof(sample))
                return -1;
            read_ring(&sample, ring, size, tail + sizeof(header), sizeof(sample));
            printf("P %" PRIu64 " %" PRIx64 "\n", sample.time, sample.ip);
            ++totals->samples;
        } else if (header.type == PERF_RECORD_LOST) {
            struct {
                uint64_t id;
                uint64_t count;
            } lost;
            if (header.size < sizeof(header) + sizeof(lost))
                return -1;
            read_ring(&lost, ring, size, tail + sizeof(header), sizeof(lost));
            printf("L %" PRIu64 " %" PRIu64 "\n", now_ns(), lost.count);
            totals->lost += lost.count;
        }
        tail += header.size;
    }
    __atomic_store_n(&meta->data_tail, tail, __ATOMIC_RELEASE);
    return ferror(stdout) ? -1 : 0;
}

int main(int argc, char** argv) {
    uint64_t tid, duration_ms;
    uint64_t period_ns = 2000000;
    if ((argc != 3 && argc != 4) ||
        parse_positive(argc > 1 ? argv[1] : "", INT_MAX, &tid) ||
        parse_positive(argc > 2 ? argv[2] : "", 60000, &duration_ms) ||
        (argc == 4 && parse_positive(argv[3], 1000000000, &period_ns)) ||
        period_ns < 100000) {
        fprintf(stderr, "Usage: producer-pc TID DURATION_MS [PERIOD_NS >= 100000]\n");
        return EXIT_FAILURE;
    }

    const struct perf_event_attr attributes = {
        .type = PERF_TYPE_SOFTWARE,
        .size = sizeof(struct perf_event_attr),
        .config = PERF_COUNT_SW_TASK_CLOCK,
        .sample_period = period_ns,
        .sample_type = PERF_SAMPLE_IP | PERF_SAMPLE_TIME,
        .disabled = 1,
        .exclude_kernel = 1,
        .exclude_hv = 1,
        .use_clockid = 1,
        .clockid = CLOCK_MONOTONIC,
        .wakeup_events = 16,
    };
    const int fd = (int)syscall(SYS_perf_event_open, &attributes, (int)tid, -1, -1,
                                PERF_FLAG_FD_CLOEXEC);
    if (fd < 0) {
        perror("perf_event_open");
        return EXIT_FAILURE;
    }

    const long page = sysconf(_SC_PAGESIZE);
    if (page <= 0) {
        perror("sysconf");
        close(fd);
        return EXIT_FAILURE;
    }
    const size_t mapped_size = 65 * (size_t)page;
    struct perf_event_mmap_page* meta = mmap(NULL, mapped_size, PROT_READ | PROT_WRITE,
                                            MAP_SHARED, fd, 0);
    if (meta == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return EXIT_FAILURE;
    }
    int ok = 0;
    struct sample_totals totals = {0, 0};
    if (meta->data_offset < (size_t)page || meta->data_offset >= mapped_size ||
        !meta->data_size || meta->data_size > mapped_size - meta->data_offset ||
        (meta->data_size & (meta->data_size - 1))) {
        fputs("Invalid perf ring layout\n", stderr);
        goto cleanup;
    }

    const uint64_t start = now_ns();
    const uint64_t deadline = start + duration_ms * 1000000;
    printf("S %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", start, tid, period_ns);
    if (ioctl(fd, PERF_EVENT_IOC_ENABLE, 0)) {
        perror("PERF_EVENT_IOC_ENABLE");
        goto cleanup;
    }
    struct pollfd ready = {.fd = fd, .events = POLLIN};
    int polling_error = 0;
    for (uint64_t current = now_ns(); current < deadline; current = now_ns()) {
        const uint64_t milliseconds = (deadline - current + 999999) / 1000000;
        const int timeout = milliseconds > 50 ? 50 : (int)milliseconds;
        if (poll(&ready, 1, timeout) == -1 && errno != EINTR) {
            perror("poll");
            polling_error = 1;
            break;
        }
        if (drain(meta, &totals)) {
            fputs("Could not read the perf ring\n", stderr);
            polling_error = 1;
            break;
        }
        if (ready.revents & (POLLHUP | POLLERR))
            break;
    }
    if (ioctl(fd, PERF_EVENT_IOC_DISABLE, 0)) {
        perror("PERF_EVENT_IOC_DISABLE");
        polling_error = 1;
    }
    if (!polling_error && !drain(meta, &totals)) {
        printf("E %" PRIu64 " %" PRIu64 " %" PRIu64 "\n", now_ns(),
               totals.samples, totals.lost);
        ok = fflush(stdout) == 0;
    }
cleanup:
    munmap(meta, mapped_size);
    close(fd);
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
