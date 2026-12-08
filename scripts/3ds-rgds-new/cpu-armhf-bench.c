#define _GNU_SOURCE

#include <errno.h>
#include <inttypes.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

struct State {
    uint32_t reg[13];
    uint32_t nzcv;
};

enum Opcode { AND, EOR, SUB, RSB, ADD, ADC, SBC, CMP, ORR, MOV, BIC, MVN };

struct Instruction {
    enum Opcode op;
    unsigned rd, rn, rm;
    uint32_t immediate;
    unsigned uses_immediate, sets_flags;
};

struct Fixture {
    const char *name;
    void (*native)(struct State *);
    const struct Instruction *code;
    size_t length;
};

#include "cpu-armhf-fixtures.h"

static struct State interpret(struct State state, const struct Fixture *fixture) {
    for (size_t i = 0; i < fixture->length; i++) {
        const struct Instruction *insn = &fixture->code[i];
        uint32_t left = state.reg[insn->rn];
        uint32_t right = insn->uses_immediate ? insn->immediate : state.reg[insn->rm];
        const unsigned carry = state.nzcv >> 29 & 1;
        uint64_t wide = 0;
        int64_t signed_result = 0;
        uint32_t value;
        switch (insn->op) {
        case RSB: {
            const uint32_t saved = left;
            left = right;
            right = saved;
        }
            /* fall through */
        case SUB:
        case CMP:
        case SBC: {
            const unsigned borrow = insn->op == SBC ? 1 - carry : 0;
            wide = (uint64_t)left + (uint32_t)~right + 1 - borrow;
            signed_result = (int64_t)(int32_t)left - (int32_t)right - borrow;
            value = (uint32_t)wide;
            break;
        }
        case ADD:
        case ADC: {
            const unsigned carry_in = insn->op == ADC ? carry : 0;
            wide = (uint64_t)left + right + carry_in;
            signed_result = (int64_t)(int32_t)left + (int32_t)right + carry_in;
            value = (uint32_t)wide;
            break;
        }
        case AND: value = left & right; break;
        case EOR: value = left ^ right; break;
        case ORR: value = left | right; break;
        case MOV: value = right; break;
        case BIC: value = left & ~right; break;
        case MVN: value = ~right; break;
        default: abort();
        }

        if (insn->sets_flags) {
            unsigned overflow = signed_result < INT32_MIN || signed_result > INT32_MAX;
            state.nzcv = (value & 0x80000000u) | ((uint32_t)(value == 0) << 30) |
                         ((uint32_t)(wide >> 32) << 29) | ((uint32_t)overflow << 28);
        }
        if (insn->op != CMP) {
            state.reg[insn->rd] = value;
        }
    }
    return state;
}

static struct State initial_state(uint32_t seed) {
    const uint32_t edges[] = {0, 1, 2, INT32_MAX, 0x80000000u, UINT32_MAX};
    struct State state = {.nzcv = (seed & 15) << 28};
    uint32_t random = seed + 1;
    for (unsigned i = 0; i < 13; i++) {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        state.reg[i] = seed < 256 ? edges[(seed >> (i % 4)) % 6] : random;
    }
    return state;
}

static uint32_t mix(uint32_t digest, const struct State *state) {
    for (unsigned i = 0; i < 13; i++) {
        digest = (digest ^ state->reg[i]) * 16777619u;
    }
    return (digest ^ state->nzcv) * 16777619u;
}

static uint64_t elapsed_ns(struct timespec first, struct timespec last) {
    const int64_t seconds = last.tv_sec - first.tv_sec;
    return (uint64_t)(seconds * INT64_C(1000000000) + last.tv_nsec - first.tv_nsec);
}

static int isolate_runner(void) {
#if defined(__aarch64__)
    const unsigned arch = AUDIT_ARCH_AARCH64;
#elif defined(__arm__)
    const unsigned arch = AUDIT_ARCH_ARM;
#else
#error Unsupported runner architecture
#endif
#define ALLOW(number) \
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, number, 0, 1), \
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
    struct sock_filter program[] = {
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
        BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, arch, 1, 0),
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
        BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        ALLOW(SYS_write),
        ALLOW(SYS_exit),
        ALLOW(SYS_exit_group),
        ALLOW(SYS_rt_sigreturn),
        ALLOW(SYS_clock_gettime),
#ifdef SYS_clock_gettime64
        ALLOW(SYS_clock_gettime64),
#endif
        BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
    };
#undef ALLOW
    const struct sock_fprog filter = {
        .len = sizeof(program) / sizeof(program[0]),
        .filter = program,
    };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 ||
        prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &filter) != 0) {
        perror("CPU runner seccomp");
        return 0;
    }
    if (syscall(SYS_getpid) != -1 || errno != EPERM) {
        fputs("CPU runner seccomp denial test failed\n", stderr);
        return 0;
    }
    fputs("CPU runner seccomp active, getpid denied with EPERM\n", stderr);
    return 1;
}

int main(int argc, char **argv) {
    char *end = NULL;
    const int build_check = argc == 2 && strcmp(argv[1], "--build-check") == 0;
    unsigned long requested = build_check ? 0 : argc == 2 ? strtoul(argv[1], &end, 10) : 1000000;
    if (!build_check && (argc > 2 || (argc == 2 && (end == argv[1] || *end || requested > 50000000)))) {
        fprintf(stderr, "Usage: %s [iterations, 0 verifies only] [--build-check]\n", argv[0]);
        return 2;
    }
    const size_t iterations = requested;
    if (setvbuf(stdout, NULL, _IONBF, 0) != 0 || (!build_check && !isolate_runner())) {
        return 1;
    }
    puts("fixture,checks,digest,guest_instructions,iterations,ns_per_call");
    for (size_t i = 0; i < sizeof(fixtures) / sizeof(fixtures[0]); i++) {
        const struct Fixture *fixture = &fixtures[i];
        uint32_t digest = 2166136261u;
        for (uint32_t seed = 0; seed < 4096; seed++) {
            struct State observed = initial_state(seed);
            struct State expected = interpret(observed, fixture);
            fixture->native(&observed);
            if (memcmp(&expected, &observed, sizeof(expected)) != 0) {
                fprintf(stderr, "%s differs for seed %" PRIu32 "\n", fixture->name, seed);
                return 1;
            }
            digest = mix(digest, &observed);
        }

        uint64_t fastest = UINT64_MAX;
        for (unsigned sample = 0; iterations && sample < 5; sample++) {
            struct State state = initial_state(17061 + sample);
            struct timespec start, end_time;
            if (clock_gettime(CLOCK_MONOTONIC_RAW, &start) != 0) {
                perror("clock_gettime");
                return 1;
            }
            for (size_t j = 0; j < iterations; j++) {
                fixture->native(&state);
            }
            if (clock_gettime(CLOCK_MONOTONIC_RAW, &end_time) != 0) {
                perror("clock_gettime");
                return 1;
            }
            const uint64_t elapsed = elapsed_ns(start, end_time);
            if (elapsed < fastest) {
                fastest = elapsed;
            }
        }
        printf("%s,4096,%08" PRIx32 ",%zu,%zu,%.3f\n", fixture->name, digest,
               fixture->length, iterations, iterations ? (double)fastest / iterations : 0);
    }
    return 0;
}
