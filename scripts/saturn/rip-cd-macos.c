/* Read a single-session Saturn Mode 1 + CD-DA disc using the macOS CD driver. */
#include <IOKit/storage/IOCDMediaBSDClient.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    RAW_SIZE = 2352,
    Q_SIZE = 16,
    READ_SIZE = RAW_SIZE + Q_SIZE,
    BATCH = 32,
    MAX_TRACK = 99,
    NO_LBA = UINT32_MAX
};

struct track {
    uint32_t start;
    uint32_t pregap;
    unsigned control;
};

struct disc {
    struct track tracks[MAX_TRACK + 1];
    unsigned last;
    uint32_t leadout;
};

static const uint8_t sync_header[] = {
    0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0
};

static bool read_toc(int fd, struct disc *disc)
{
    union {
        CDTOC toc;
        uint8_t buffer[4096];
    } storage = {0};
    dk_cd_read_toc_t request = {
        .format = kCDTOCFormatTOC,
        .formatAsTime = 1,
        .bufferLength = sizeof(storage.buffer),
        .buffer = storage.buffer
    };
    if (ioctl(fd, DKIOCCDREADTOC, &request) < 0) {
        perror("Read CD table of contents");
        return false;
    }
    CDTOC *toc = &storage.toc;
    const uint32_t size = OSSwapBigToHostInt16(toc->length) + 2u;
    if (size < sizeof(*toc) || size > request.bufferLength || size > sizeof(storage.buffer) ||
        toc->sessionFirst != 1 || toc->sessionLast != 1) {
        fprintf(stderr, "Expected one complete CD session.\n");
        return false;
    }

    for (unsigned i = 1; i <= MAX_TRACK; i++)
        disc->tracks[i] = (struct track){NO_LBA, NO_LBA, 0};
    disc->leadout = NO_LBA;

    for (uint32_t i = 0; i < CDTOCGetDescriptorCount(toc); i++) {
        const CDTOCDescriptor *d = &toc->descriptors[i];
        const unsigned point = d->point;
        if (d->session != 1 || d->adr != 1)
            continue;
        if (point == 0xa1) {
            disc->last = d->p.minute;
        } else if (point == 0xa2 || (point >= 1 && point <= MAX_TRACK)) {
            if (d->p.second >= 60 || d->p.frame >= 75 || (d->p.minute == 0 && d->p.second < 2))
                return false;
            const uint32_t lba = CDConvertMSFToLBA(d->p);
            if (point == 0xa2)
                disc->leadout = lba;
            else
                disc->tracks[point] = (struct track){lba, NO_LBA, d->control};
        }
    }

    if (!disc->last || disc->last > MAX_TRACK || disc->leadout == NO_LBA ||
        disc->tracks[1].start != 0 || !(disc->tracks[1].control & 4)) {
        fprintf(stderr, "Expected a data track starting at LBA 0 and a valid lead-out.\n");
        return false;
    }
    for (unsigned i = 1; i <= disc->last; i++) {
        const struct track *t = &disc->tracks[i];
        if (t->start >= disc->leadout ||
            (i > 1 && ((t->control & 4) || t->start <= disc->tracks[i - 1].start))) {
            fprintf(stderr, "Track %u is missing or unsupported. Only audio may follow track 1.\n", i);
            return false;
        }
    }
    return true;
}

static bool read_sectors(int fd, uint32_t lba, unsigned count, uint8_t *buffer)
{
    dk_cd_read_t request = {
        .offset = (uint64_t)lba * READ_SIZE,
        .sectorArea = kCDSectorAreaSync | kCDSectorAreaHeader | kCDSectorAreaSubHeader |
                      kCDSectorAreaUser | kCDSectorAreaAuxiliary | kCDSectorAreaSubChannelQ,
        .sectorType = kCDSectorTypeUnknown,
        .bufferLength = count * READ_SIZE,
        .buffer = buffer
    };
    if (ioctl(fd, DKIOCCDREAD, &request) < 0)
        return false;
    if (request.bufferLength != count * READ_SIZE) {
        errno = EIO;
        return false;
    }
    return true;
}

static unsigned bcd(uint8_t v)
{
    return (v >> 4) * 10 + (v & 15);
}

static bool valid_bcd(uint8_t v)
{
    return (v >> 4) < 10 && (v & 15) < 10;
}

static bool valid_q(const uint8_t *q)
{
    uint16_t crc = 0;
    for (unsigned i = 0; i < 10; i++) {
        crc ^= (uint16_t)q[i] << 8;
        for (unsigned bit = 0; bit < 8; bit++)
            crc = (uint16_t)((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
    }
    const uint16_t stored = ((uint16_t)q[10] << 8) | q[11];
    return (uint16_t)(crc ^ 0xffffu) == stored;
}

static void record_pregap(struct disc *disc, uint32_t lba, const uint8_t *q)
{
    if ((q[0] & 15) != 1 || q[2] != 0 || !valid_bcd(q[1]) ||
        !valid_bcd(q[7]) || !valid_bcd(q[8]) || !valid_bcd(q[9]) ||
        bcd(q[8]) >= 60 || bcd(q[9]) >= 75 || !valid_q(q))
        return;
    const unsigned number = bcd(q[1]);
    if (number < 2 || number > disc->last)
        return;

    // Some drives return Q for a neighboring sector at a track boundary.
    const uint32_t fad = (bcd(q[7]) * 60 + bcd(q[8])) * 75 + bcd(q[9]);
    if (fad < 150 || fad < lba + 149 || fad > lba + 151)
        return;
    const uint32_t address = fad - 150;
    struct track *t = &disc->tracks[number];
    if (address > disc->tracks[number - 1].start && address < t->start && address < t->pregap)
        t->pregap = address;
}

static bool mode1_header(const uint8_t *sector, uint32_t lba)
{
    const CDMSF msf = CDConvertLBAToMSF(lba);
    return !memcmp(sector, sync_header, sizeof(sync_header)) &&
           sector[15] == 1 && valid_bcd(sector[12]) && valid_bcd(sector[13]) &&
           valid_bcd(sector[14]) && bcd(sector[12]) == msf.minute &&
           bcd(sector[13]) == msf.second && bcd(sector[14]) == msf.frame;
}

static void make_edc_table(uint32_t table[256])
{
    for (unsigned i = 0; i < 256; i++) {
        uint32_t edc = i;
        for (unsigned bit = 0; bit < 8; bit++)
            edc = (edc >> 1) ^ ((edc & 1) ? UINT32_C(0xd8018001) : 0);
        table[i] = edc;
    }
}

static bool valid_mode1(const uint8_t *sector, const uint32_t table[256])
{
    uint32_t edc = 0;
    for (unsigned i = 0; i < 2064; i++)
        edc = (edc >> 8) ^ table[(edc ^ sector[i]) & 255];
    return edc == ((uint32_t)sector[2064] | ((uint32_t)sector[2065] << 8) |
                   ((uint32_t)sector[2066] << 16) | ((uint32_t)sector[2067] << 24));
}

static bool rip(int fd, struct disc *disc, FILE *image, uint32_t first_audio_pregap)
{
    uint8_t buffer[BATCH][READ_SIZE];
    uint32_t edc_table[256];
    make_edc_table(edc_table);
    uint32_t data_end = disc->last == 1 ? disc->leadout : disc->tracks[2].start;
    if (first_audio_pregap != NO_LBA)
        data_end = first_audio_pregap;
    uint32_t next_progress = 0;

    for (uint32_t lba = 0; lba < disc->leadout;) {
        unsigned count = disc->leadout - lba < BATCH ? disc->leadout - lba : BATCH;
        // Do not ask the drive for data and audio in the same MMC command.
        if (lba < data_end && count > data_end - lba)
            count = data_end - lba;
        while (count > 1 && !read_sectors(fd, lba, count, buffer[0]))
            count /= 2;
        if (count == 1) {
            bool read_ok = false;
            for (unsigned attempt = 0; attempt < 3 && !read_ok; attempt++)
                read_ok = read_sectors(fd, lba, 1, buffer[0]);
            if (!read_ok) {
                fprintf(stderr, "Could not read LBA %u: %s\n", lba, strerror(errno));
                return false;
            }
        }

        for (unsigned i = 0; i < count; i++) {
            const uint32_t address = lba + i;
            uint8_t *sector = buffer[i];
            if (address < data_end) {
                bool header = mode1_header(sector, address);
                if (!header || !valid_mode1(sector, edc_table)) {
                    for (unsigned attempt = 0; attempt < 3; attempt++) {
                        if (read_sectors(fd, address, 1, sector)) {
                            header = mode1_header(sector, address);
                            if (header && valid_mode1(sector, edc_table))
                                break;
                        }
                    }
                }
                record_pregap(disc, address, sector + RAW_SIZE);
                if (!header && data_end == disc->tracks[2].start && address > 16 &&
                    disc->last > 1 && disc->tracks[2].pregap != NO_LBA &&
                    address >= disc->tracks[2].pregap) {
                    data_end = address;
                } else if (!header || !valid_mode1(sector, edc_table)) {
                    fprintf(stderr, "Mode 1 header or checksum failed at LBA %u.\n", address);
                    return false;
                }
            } else {
                if (address == first_audio_pregap && mode1_header(sector, address)) {
                    fprintf(stderr, "Specified audio pregap starts inside the Mode 1 track.\n");
                    return false;
                }
                record_pregap(disc, address, sector + RAW_SIZE);
            }
            if (fwrite(sector, RAW_SIZE, 1, image) != 1) {
                perror("Write disc.bin");
                return false;
            }
        }

        lba += count;
        if (lba >= next_progress || lba == disc->leadout) {
            fprintf(stderr, "\rRead %u / %u sectors (%u%%)", lba, disc->leadout,
                    lba * 100 / disc->leadout);
            next_progress = lba + 4096;
        }
    }
    fputc('\n', stderr);
    if (disc->last > 1 && data_end < disc->tracks[2].start)
        disc->tracks[2].pregap = data_end;
    return true;
}

static void write_index(FILE *cue, unsigned index, uint32_t lba)
{
    fprintf(cue, "    INDEX %02u %02u:%02u:%02u\n",
            index, lba / 4500, (lba / 75) % 60, lba % 75);
}

static bool write_cue(FILE *cue, const struct disc *disc)
{
    fprintf(cue, "FILE \"disc.bin\" BINARY\n");
    for (unsigned i = 1; i <= disc->last; i++) {
        const struct track *t = &disc->tracks[i];
        fprintf(cue, "  TRACK %02u %s\n", i, (t->control & 4) ? "MODE1/2352" : "AUDIO");
        if (t->control & 11)
            fprintf(cue, "    FLAGS%s%s%s\n", (t->control & 1) ? " PRE" : "",
                    (t->control & 2) ? " DCP" : "", (t->control & 8) ? " 4CH" : "");
        if (t->pregap != NO_LBA)
            write_index(cue, 0, t->pregap);
        write_index(cue, 1, t->start);
    }
    return !ferror(cue);
}

int main(int argc, char **argv)
{
    if (argc != 3 && argc != 4) {
        fprintf(stderr, "Usage: %s /dev/rdiskN new-output-directory [track-02-index-00-LBA]\n", argv[0]);
        return 2;
    }

    const int fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
        perror(argv[1]);
        return 1;
    }
    struct stat device;
    struct disc disc = {0};
    if (fstat(fd, &device) < 0 || !S_ISCHR(device.st_mode) || !read_toc(fd, &disc)) {
        close(fd);
        fprintf(stderr, "Could not identify a supported CD in %s.\n", argv[1]);
        return 1;
    }
    uint32_t first_audio_pregap = NO_LBA;
    if (argc == 4) {
        char *end;
        errno = 0;
        const unsigned long lba = strtoul(argv[3], &end, 10);
        if (errno || !argv[3][0] || *end || disc.last < 2 || lba <= 16 || lba >= disc.tracks[2].start) {
            fprintf(stderr, "Invalid track 02 INDEX 00 LBA for this disc.\n");
            close(fd);
            return 2;
        }
        first_audio_pregap = (uint32_t)lba;
    }
    if (mkdir(argv[2], 0755) < 0) {
        perror(argv[2]);
        close(fd);
        return 1;
    }

    fprintf(stderr, "%u tracks, %u sectors.\n", disc.last, disc.leadout);
    const int dir = open(argv[2], O_RDONLY | O_DIRECTORY);
    bool ok = false;
    if (dir >= 0) {
        const int image_fd = openat(dir, "disc.bin", O_WRONLY | O_CREAT | O_EXCL, 0644);
        FILE *image = image_fd < 0 ? NULL : fdopen(image_fd, "wb");
        if (image) {
            ok = rip(fd, &disc, image, first_audio_pregap);
            if (fclose(image) != 0) {
                perror("Close disc.bin");
                ok = false;
            }
        } else {
            perror("Create disc.bin");
            if (image_fd >= 0)
                close(image_fd);
        }
        if (ok) {
            const int cue_fd = openat(dir, "disc.cue", O_WRONLY | O_CREAT | O_EXCL, 0644);
            FILE *cue = cue_fd < 0 ? NULL : fdopen(cue_fd, "w");
            ok = cue && write_cue(cue, &disc);
            if (cue) {
                if (fclose(cue) != 0)
                    ok = false;
            } else {
                perror("Create disc.cue");
                if (cue_fd >= 0)
                    close(cue_fd);
            }
        }
        if (!ok) {
            unlinkat(dir, "disc.cue", 0);
            unlinkat(dir, "disc.bin", 0);
        }
        close(dir);
    } else {
        perror("Open output directory");
    }
    close(fd);

    if (!ok) {
        rmdir(argv[2]);
        return 1;
    }
    printf("%s/disc.cue\n%s/disc.bin\n", argv[2], argv[2]);
    return 0;
}
