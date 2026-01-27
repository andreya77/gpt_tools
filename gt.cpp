#include "gt.h"
//#define VERBOSE true
#define VERBOSE false
bool IN_VERBOSE_MODE = VERBOSE;
bool DO_REAL_WRITE = false;

constexpr int READ_BUFFER_SIZE = LBA_IN_BUF * LBA_SIZE;

uint64_t lba_offs(const void *p)
{
    //DEBUG("P: %p, R: %p\n", p, read_buf);
    const unsigned char *ptr = (const unsigned char *)p;
    if ((read_buf <= ptr) &&
        (ptr <= read_buf +  READ_BUFFER_SIZE)) {
        assert((ptr - read_buf) % LBA_SIZE == 0);
        return ((ptr - read_buf) / LBA_SIZE);
    }

    if ((read_buf_dst <= ptr) &&
        (ptr <= read_buf_dst  +  READ_BUFFER_SIZE)) {
        assert((ptr - read_buf_dst) % LBA_SIZE == 0);
        return ((ptr - read_buf_dst) / LBA_SIZE);
    }
    assert(false);
}

uint32_t crc32(const unsigned char *buf, size_t len, uint32_t crc)
{
    static uint32_t table[256];
    static int table_initialized;

    if (!table_initialized) {
        for (size_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (size_t j = 0; j < 8; ++j) {
                c = (c & 1) ? (0xEDB88320 ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        table_initialized = 1;
    }

    crc = ~crc;
    while (len--) {
        crc = table[(crc ^ *buf++) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

int RDWR()
{
    if (DO_REAL_WRITE)
        return O_RDWR;
    return O_RDONLY;
}

/////////////////////////////////////////////////////////////////////////////////////
int print_usage()
{
    printf("Usage: gpt_tool [-f|-v] <cmd>\n"
           "Where cmd is\n"
           "\tdi/disk_info <drive>                  : print disk info (size, partition infor)\n"
           "\tpi/part_info <drive> <partition_idx>  : print GPT partition info\n"
           "\tct/copy_table <drive_src> <drive_dst> : install partition table from drive_src to drive_dst\n"
           "\tep/expand_partition <drive> idx extra_size_lba : add _extra_size (in sectors) to partition idx\n"
           "\tsp/shift_partition <drive> idx shift_lba : move partition idx and further to shift_lba blocks\n"
           "\tse/set_entry <drive> idx first_lba last_lba : set partition's first and last lba\n"
           "\tguid/set_partition_guid <drive> idx new_guid : set partition's guid (to keep both drives)\n"
           "\tdd/part_copy <drive_src> <drive_dst> part_number : copy partition from src to dst\n"
          );
    return 0;
}

void print_hex_data(unsigned char *data, int data_size, const char *start_string, const char *fmt, const char *end_string)
{
    if (IN_VERBOSE_MODE)
    {
        printf("%s", start_string);
        for (int i=0; i<data_size; i++)
            printf(fmt, data[i]);
        printf("%s", end_string);
    }
}

void print_UTF16_str(unsigned char *data, int data_size, const char *start_string, const char *fmt, const char *end_string)
{
    printf("%s", start_string);
    for (int i=0; i<data_size; i++)
        if (data[i] != 0) {
            printf(fmt, data[i]);
        }
    printf("%s", end_string);
}

int pseudo_write(int fd, void *ptr, size_t size, off_t pos, void * buf, int bufsize)
{
    if (DO_REAL_WRITE)
        return debug_write(fd, ptr, size, pos, buf, bufsize);
    DEBUG("pseudo_write(fd: %d, lba_addr: %ld, size: %ld/0x%lx, pos: %ld/0x%lx)\n", fd, ((unsigned char *)ptr - (unsigned char *)buf)/LBA_SIZE, size/LBA_SIZE, size/LBA_SIZE, pos/LBA_SIZE, pos/LBA_SIZE);
    return size;
}

int debug_write(int fd, void *ptr, size_t size, off_t pos, void * buf, int bufsize)
{
    assert(((unsigned char *)ptr - (unsigned char *)buf >= 0)
            && (((unsigned char *)ptr + size) <= ((unsigned char *)buf + bufsize)));
    DEBUG("pwrite(fd: %d, lba_addr: %ld, size: %ld/0x%lx, pos: %ld/0x%lx)\n", fd, ((unsigned char *)ptr - (unsigned char *)buf)/LBA_SIZE, size/LBA_SIZE, size/LBA_SIZE, pos/LBA_SIZE, pos/LBA_SIZE);
    return pwrite(fd, ptr, size, pos);
}

int debug_read(int fd, void *ptr, size_t size, off_t pos, void * buf, int bufsize)
{
    assert((((unsigned char *)ptr - (unsigned char *)buf) >= 0) &&
           (((unsigned char *)ptr + size) <= ((unsigned char *)buf + bufsize)));
    DEBUG("pread(fd: %d, lba_addr: %ld, size: %ld/0x%lx, pos: %ld/0x%lx)\n", fd, ((unsigned char *)ptr - (unsigned char *)buf)/LBA_SIZE, size/LBA_SIZE, size/LBA_SIZE, pos/LBA_SIZE, pos/LBA_SIZE);
    return pread(fd, ptr, size, pos);
}

/////////////////////////////////////////////////////////////////////////////////////
disk::disk(const char *path, int opt)
    :   path_(path),
    fd_(-1),
    size_(0)
{
    do
    {
        if (path_ == nullptr)
            break;
        fd_ = open(path_, opt, 0);
        if (fd_ < 0) {
            fprintf(stderr, "Unable to open drive \"%s\"", path_);
            perror(":");
            break;
        }
        size_ = (size_t)lseek(fd_, 0, SEEK_END);
        lseek(fd_, 0, SEEK_CUR);

    } while(0);
    assert(ok());
    DEBUG("disk(%s, 0x%x) fd: %d\n", path, opt, fd_);
    info(VERBOSE);
}

void disk::info(bool verbose)
{
    if (verbose)
        printf("DISK (%s, %ld/0x%lx bytes, %ld/0x%lx lba, %ld/0x%lx MB, %ld GB, fd: %d)\n",
                path_, size(), size(), size_lba(), size_lba(), size_MB(), size_MB(), size_GB(), fd_);
}

/////////////////////////////////////////////////////////////////////////////////////

struct MBR_PE * mbr::get_pe(int pe_idx)
{
    assert(ok());
    assert(pe_idx >= 0 && pe_idx < 4);
    return (&loc_->pe[pe_idx]);
}

struct MBR *mbr::operator()()
{
    assert(ok());
    return loc_;
}

void mbr::info(bool verbose)
{
    assert(ok());
    int offs_lba = (read_buf - (unsigned char *)(loc_))/LBA_SIZE;
    if (verbose)
        printf("MBR@%d: sig: 0x%x, [0] status: 0x%x, type: 0x%x, start: %d/0x%x, len: %d/0x%x lba, size: %f MB\n",
                offs_lba, loc_->status,
                loc_->pe[0].status, loc_->pe[0].type,
                loc_->pe[0].lba_start, loc_->pe[0].lba_start,
                loc_->pe[0].lba_len, loc_->pe[0].lba_len,
                (float)(loc_->pe[0].lba_len) * LBA_SIZE / 1024 /1024
              );
}

/////////////////////////////////////////////////////////////////////////////////////

bool gpt::ok(bool verify_crc)
{
    if (verify_crc)
    {
        uint32_t old_gpt_crc = hdr_->gpt_crc;
        uint32_t crc;
        hdr_->gpt_crc = 0;
        crc = crc32((unsigned char *)hdr_, hdr_->header_size, 0);
        hdr_->gpt_crc = old_gpt_crc ;
        return ((hdr_->revision == 0x10000) && (hdr_->header_size == 0x5c) && (hdr_->gpt_crc == crc));
    }
    return ((hdr_->revision == 0x10000) && (hdr_->header_size == 0x5c));
};

void gpt::set_pe_crc32(uint32_t pe_crc32)
{
    assert(ok());
    DEBUG("set_pe_crc3: %x --> %x\n", hdr_->pe_crc32, pe_crc32);
    hdr_->pe_crc32 = pe_crc32;
};

void gpt::update_crc()
{
    assert(ok());
    DEBUG("update_crc: %x --> ", hdr_->gpt_crc);
    hdr_->gpt_crc = 0;
    hdr_->gpt_crc = crc32((unsigned char *)hdr_, hdr_->header_size, 0);
    DEBUG(" --> %x\n", hdr_->gpt_crc);
};

void gpt::info(bool verbose)
{
    assert(ok(true));
    int offs_lba = ((unsigned char *)(const_cast<struct GPT_HEADER *>(hdr_)) - read_buf)/LBA_SIZE;
    if (verbose)
        printf("GPT@%d: hdr_size: %d bytes, current lba: %ld/0x%lx, copy lba: %ld/0x%lx, first_usable lba: %ld/0x%lx, last_usable lba: %ld/0x%lx, pe_start lba: %ld/0x%lx, pe_total entries: %d/0x%x, entry size: %d bytes, PE size: %d/0x%x lba\n",
                offs_lba, hdr_->header_size,
                hdr_->current_lba, hdr_->current_lba,
                hdr_->backup_lba, hdr_->backup_lba,
                hdr_->first_usable_lba, hdr_->first_usable_lba,
                hdr_->last_usable_lba, hdr_->last_usable_lba,
                hdr_->pe_lba, hdr_->pe_lba,
                hdr_->pe_total, hdr_->pe_total, hdr_->pe_size,
                (hdr_->pe_total * hdr_->pe_size)/LBA_SIZE,
                (hdr_->pe_total * hdr_->pe_size)/LBA_SIZE);
}

/////////////////////////////////////////////////////////////////////////////////////

pe_array::pe_array(struct GPT_ENTRY * pe_start, int pe_cnt, int pe_size)
    :   pe_start_(pe_start),
    pe_cnt_(pe_cnt),
    pe_size_(pe_size)
{
    assert(ok());
    DEBUG("pe_array::pe_array(%ld, %d, %d)\n", lba_offs(pe_start_), pe_cnt_, pe_size_);
}

struct GPT_ENTRY * pe_array::operator[](int idx)
{
    assert(idx < pe_cnt_);
    struct GPT_ENTRY *pe = (struct GPT_ENTRY *)((char *)pe_start_ + (pe_size_ * idx));
    //DEBUG("pe_start: %p, idx: %d, pe: %p\n", pe_start_, idx, pe);
    return pe;
}

void pe_array::info(bool verbose, int idx)
{
    assert(idx < pe_cnt_);
    struct GPT_ENTRY *pe = (struct GPT_ENTRY *)((char *)pe_start_ + (pe_size_ * idx));
    if (verbose)
    {
        printf("PE@%ld pe[%d] attr: 0x%lx first: %ld/0x%lx, last: %ld/0x%lx, size: %ld/0x%lx sec, size: %ld/0x%lx MB, size: %ld/0x%lx GB,",
                lba_offs(pe_start_), idx, pe->attributes,
                pe->first_lba, pe->first_lba,
                pe->last_lba, pe->last_lba,
                csize_lba((pe->last_lba - pe->first_lba + 1) * LBA_SIZE),
                csize_lba((pe->last_lba - pe->first_lba + 1) * LBA_SIZE),
                csize_MB((pe->last_lba - pe->first_lba + 1) * LBA_SIZE),
                csize_MB((pe->last_lba - pe->first_lba + 1) * LBA_SIZE),
                csize_GB((pe->last_lba - pe->first_lba + 1) * LBA_SIZE),
                csize_GB((pe->last_lba - pe->first_lba + 1) * LBA_SIZE));
        print_hex_data((unsigned char *)(&pe->unique_guid), 16, " part_guid: ", "%02x", "");
        print_hex_data((unsigned char *)(&pe->type_guid), 16, " fs_guid: ", "%02x", "");
        print_UTF16_str((unsigned char *)(pe->name), pe_size_ - offsetof(struct GPT_ENTRY, name),
                " name: \"", "%c", "\"\n");
    }
    else
    {
        printf("part: %d first: %ld last: %ld attr: 0x%lx",
                idx, pe->first_lba, pe->last_lba, pe->attributes);
        print_UTF16_str((unsigned char *)(pe->name), pe_size_ - offsetof(struct GPT_ENTRY, name),
                " name: \"", "%c", "\"\n");
    }
}

uint32_t pe_array::crc32()
{
    return ::crc32((unsigned char *)pe_start_, pe_cnt_ * pe_size_, 0);
}


/////////////////////////////////////////////////////////////////////////////////////////////
int read_mbr_gpt_entries(disk & disk, unsigned char * rb, mbr & src_mbr, gpt & src_gpt, pe_array & pe)
{
    do
    {
        if (PREADB(disk(), rb, sizeof(struct MBR), 0, rb, (LBA_IN_BUF * LBA_SIZE)) != sizeof(struct MBR)) {
            perror("Unable to read MBR");
            break;
        }

        src_mbr.set((struct MBR *)rb);
        assert(src_mbr.ok());

        off_t offs = src_mbr.get_pe(0)->lba_start * LBA_SIZE;
        if (PREADB(disk(), rb + offs, LBA_SIZE, offs, rb, (LBA_IN_BUF * LBA_SIZE)) != LBA_SIZE) {
            perror("Unable to read GPT header");
            break;
        }
        src_gpt.set((struct GPT_HEADER *)(rb + offs));
        assert(src_gpt.ok(true));

        // read PE - just to find the number of partitions
        const GPT_HEADER * hdr = src_gpt();
        offs = hdr->pe_lba * LBA_SIZE;
        if (PREADB(disk(), rb + offs, hdr->pe_size * hdr->pe_total, offs, rb, (LBA_IN_BUF * LBA_SIZE)) != hdr->pe_size * hdr->pe_total) {
            perror("Unable to read partition entries");
            break;
        }
        pe.set((struct GPT_ENTRY *)(read_buf + offs), hdr->pe_total, hdr->pe_size);
        return 0;
    } while(0);
    return -1;
}

int write_mbr_gpt_entries(disk & dst_disk, mbr & src_mbr, gpt & src_gpt, pe_array & pe)
{
    do {
        if (PWRITE(dst_disk(), src_mbr(), sizeof(struct MBR), 0) != sizeof(struct MBR)) {
            perror("Unable to write MBR");
            break;
        }

        src_gpt.set_pe_crc32(pe.crc32());
        src_gpt.update_crc();

        if (PWRITE(dst_disk(), src_gpt(), LBA_SIZE, src_mbr.get_pe(0)->lba_start * LBA_SIZE) != LBA_SIZE) {
            perror("Unable to write top GPT header");
            break;
        }

        // update top GPT entries "as is"
        const GPT_HEADER * hdr = src_gpt();
        if (PWRITE(dst_disk(), pe[0], pe.size_lba() * LBA_SIZE, hdr->pe_lba * LBA_SIZE) != pe.size_lba() * LBA_SIZE) {
            perror("Unable to wrte top GPT entries");
            break;
        }

        DEBUG("GPT first & last usable: %ld/0x%lx %ld/0x%lx\n",
            src_gpt()->first_usable_lba, src_gpt()->first_usable_lba,
            src_gpt()->last_usable_lba, src_gpt()->last_usable_lba);
        DEBUG("GPT PE at end: %ld/0x%lx\n", dst_disk.size_lba() - pe.size_lba() - 1, dst_disk.size_lba() - pe.size_lba() - 1);
        // update bottom copy GPT entries "as is"
        if (PWRITE(dst_disk(), pe[0], pe.size_lba() * LBA_SIZE, (dst_disk.size_lba() - pe.size_lba() - 1) * LBA_SIZE) != pe.size_lba() * LBA_SIZE) {
            perror("Unable to wrte top GPT entries");
            break;
        }
        uint64_t t1, t2;
        struct GPT_HEADER * h = src_gpt();
        t1 = h->current_lba;
        t2 = h->backup_lba;

        src_gpt.set_backup_lba(t1);
        src_gpt.set_current_lba(t2);

        src_gpt.set_pe_lba(t2 - pe.size_lba());
        DEBUG("pe_start: %ld/0x%lx\n", src_gpt()->pe_lba, src_gpt()->pe_lba);
        src_gpt.update_crc();
        if (PWRITE(dst_disk(), src_gpt(), LBA_SIZE, h->current_lba * LBA_SIZE) != LBA_SIZE) {
            perror("Unable to wrte copy of GPT header");
            break;
        }
        return 0;
    } while(0);
    return -1;
}

/////////////////////////////////////////////////////////////////////////////////////////////

int disk_info(disk &src_disk)
{
    assert(src_disk.ok());
    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(src_disk, read_buf, src_mbr, src_gpt, pe);

    int used_partitions = 0;
    const GPT_HEADER * hdr = src_gpt();

    for (int i = 0; i < hdr->pe_total; i++ )
    {
        struct GPT_ENTRY *p = pe[i];
        if ((p->first_lba != 0) && (p->last_lba != 0))
            used_partitions++;
        else
            break;
    }

    if (IN_VERBOSE_MODE) {
        src_disk.info(true);
        src_mbr.info(true);
        src_gpt.info(true);
    } else {
        printf("path: %s sectors: %ld partitions: %d\n",
                src_disk.path(), src_disk.size_lba(), used_partitions);
    }

    // read second GPT header into "top header's buffer"
    off_t read_offs = src_gpt()->backup_lba * LBA_SIZE;
    if (PREAD(src_disk(), (unsigned char *)(src_gpt()), LBA_SIZE, read_offs) != LBA_SIZE) {
        perror("Unable to read GPT header");
        assert(false);
    }
    assert(src_gpt.ok(true));
    // print second/bottom gpt header (just to make sure it's ok)
    if (IN_VERBOSE_MODE) {
        src_gpt.info(true);
    }
    return 0;
}

int part_info(disk & src_disk, int idx)
{
    do
    {
        assert(src_disk.ok());
        mbr src_mbr;
        gpt src_gpt;
        pe_array pe;
        read_mbr_gpt_entries(src_disk, read_buf, src_mbr, src_gpt, pe);

        if (idx >= 0) {
            pe.info(IN_VERBOSE_MODE, idx);
        } else {
            for (int i = 0; ; i++ ) {
                struct GPT_ENTRY *p = pe[i];
                if ((p->first_lba != 0) && (p->last_lba != 0))
                    pe.info(IN_VERBOSE_MODE, i);
                else
                    break;
            }
        }
        return 0;
    } while(0);
    return 1;
}

int copy_tables(disk & src_disk, disk & dst_disk)
{   // partition entries are still same, just GPT location is changed.
    // besides, we need to keep same the possible gap between 'last_usable' and bottom partition entries

    // since we just "update source data" and write them to second drive, we don't need a second read buffer
    assert(src_disk.ok());
    assert(dst_disk.ok());
    src_disk.info();
    dst_disk.info();

    int64_t delta_size = dst_disk.size_lba() - src_disk.size_lba();
    DEBUG("The disk size is increased by %ld sectors/lba\n", delta_size);
    assert((!DO_REAL_WRITE) || (delta_size >= 0));

    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(src_disk, read_buf, src_mbr, src_gpt, pe);

    // resize partition entry in MBR and write it
    struct MBR_PE * mbr_entry = src_mbr.get_pe(0);

    /*
       if (dst_disk.size_lba() > 0xffffffff)
       mbr_entry->lba_len = 0xffffffff;
       else
       mbr_entry->lba_len = dst_disk.size_lba() - 1;
     */
    if (mbr_entry->lba_len + delta_size > 0xffffffff)
        mbr_entry->lba_len = 0xffffffff;
    else
        mbr_entry->lba_len += delta_size;


    // resize top GPT header and write top copy
    /*
       src_gpt.set_backup_lba(dst_disk.size_lba() - 1);
       src_gpt.set_last_usable_lba(dst_disk.size_lba() - pe.size_lba() - 2);
     */
    src_gpt()->backup_lba += delta_size;
    src_gpt()->last_usable_lba += delta_size;

    return write_mbr_gpt_entries(dst_disk, src_mbr, src_gpt, pe);
}

int set_entry(disk & dst_disk, int pe_idx, uint64_t first_lba, uint64_t last_lba)
{
    assert(dst_disk.ok());
    dst_disk.info();

    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(dst_disk, read_buf, src_mbr, src_gpt, pe);

    struct GPT_ENTRY *part = pe[pe_idx];
    DEBUG("Old: first: %ld last: %ld, cnt: %ld, New first: %ld last %ld, cnt: %ld\n",
            part->first_lba, part->last_lba, part->last_lba - part->first_lba + 1,
            first_lba, last_lba, last_lba - first_lba + 1);
    assert((part->last_lba - part->first_lba) <= (last_lba - first_lba));

    part->last_lba = last_lba;
    part->first_lba = first_lba;

    return write_mbr_gpt_entries(dst_disk, src_mbr, src_gpt, pe);
}

int set_part_guid(disk & dst_disk, int pe_idx, uint64_t first_8bytes, uint64_t last_8bytes)
{
    assert(dst_disk.ok());
    dst_disk.info();

    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(dst_disk, read_buf, src_mbr, src_gpt, pe);

    struct GPT_ENTRY *part = pe[pe_idx];
    //unique_guid
    uint64_t *first_half_guid = (uint64_t *)(&part->unique_guid);
    uint64_t *second_half_guid = first_half_guid + 1;

    DEBUG("Old: guid: 0x%08lx%08lx, New guid: 0x%lx%lx\n",
            *first_half_guid, *second_half_guid, first_8bytes, last_8bytes);
    *first_half_guid = first_8bytes;
    *second_half_guid = last_8bytes;

    return write_mbr_gpt_entries(dst_disk, src_mbr, src_gpt, pe);
}

int expand_partition(disk & dst_disk, int pe_idx, uint64_t extra_size)
{
    assert(dst_disk.ok());
    dst_disk.info();

    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(dst_disk, read_buf, src_mbr, src_gpt, pe);

    const GPT_HEADER * hdr = src_gpt();
    struct GPT_ENTRY *part = pe[pe_idx];

    uint64_t move_after_pos = part->last_lba;

    for (int i = 0; ; i++ ) {
        struct GPT_ENTRY *p = pe[i];
        uint64_t f = p->first_lba;
        uint64_t l = p->last_lba;

        if ((p->first_lba != 0) && (p->last_lba != 0)) {
            if (i == pe_idx) {
                p->last_lba += extra_size;
                printf("%d first: %ld, last: %ld -> %ld\n",
                        i, p->first_lba, l, p->last_lba);
            }else if (p->first_lba > move_after_pos ) {
                p->first_lba += extra_size;
                p->last_lba += extra_size;
                printf("%d first: %ld->%ld, last: %ld -> %ld\n",
                        i, f, p->first_lba, l, p->last_lba);
            }
            assert(p->last_lba < hdr->backup_lba - pe.size_lba());
        }
        else
            break;
    }
    return write_mbr_gpt_entries(dst_disk, src_mbr, src_gpt, pe);
}

int shift_partition(disk & dst_disk, int pe_idx, uint64_t extra_size)
{
    assert(dst_disk.ok());
    dst_disk.info();

    mbr src_mbr;
    gpt src_gpt;
    pe_array pe;
    read_mbr_gpt_entries(dst_disk, read_buf, src_mbr, src_gpt, pe);

    const GPT_HEADER * hdr = src_gpt();
    struct GPT_ENTRY *part = pe[pe_idx];

    uint64_t move_after_pos = part->first_lba;

    for (int i = 0; ; i++ ) {
        struct GPT_ENTRY *p = pe[i];
        uint64_t f = p->first_lba;
        uint64_t l = p->last_lba;

        if ((p->first_lba != 0) && (p->last_lba != 0)) {
            if (p->first_lba >= move_after_pos ) {
                p->first_lba += extra_size;
                p->last_lba += extra_size;
                printf("%d first: %ld->%ld, last: %ld -> %ld\n",
                        i, f, p->first_lba, l, p->last_lba);
            }
            assert(p->last_lba < hdr->backup_lba - pe.size_lba());
        }
        else
            break;
    }
    return write_mbr_gpt_entries(dst_disk, src_mbr, src_gpt, pe);
}

static int copy_lbas(disk & src_disk, disk & dst_disk, uint64_t src_lba_start,
        uint64_t dst_lba_start, uint64_t lba_cnt)
{
    int lbas_per_write = 20;
    unsigned char * iobuf = (unsigned char *)malloc(LBA_SIZE * lbas_per_write);
    assert(iobuf != nullptr);

    uint64_t i = 0;
    IN_VERBOSE_MODE = false;
    while (i < lba_cnt)
    {
        if (lba_cnt - i < lbas_per_write)
           lbas_per_write = lba_cnt - i;

        if (PREADB(src_disk(), iobuf, LBA_SIZE * lbas_per_write, (src_lba_start + i) * LBA_SIZE, iobuf, LBA_SIZE * lbas_per_write) != (LBA_SIZE * lbas_per_write)) {
            fprintf(stderr, "unable to read %d sectors pos: %ld\n",
                    lbas_per_write, src_lba_start + i);
            perror(":");
            break;
        }
        if (PWRITEB(dst_disk(), iobuf, LBA_SIZE * lbas_per_write, (dst_lba_start + i) * LBA_SIZE, iobuf, LBA_SIZE * lbas_per_write) != (LBA_SIZE * lbas_per_write)) {
            fprintf(stderr, "unable to write %d sectors pos: %ld\n",
                    lbas_per_write, dst_lba_start + i);
            perror(":");
            break;
        }
        i+=lbas_per_write;
        printf("\r%ld%% : %ld of %ld", (i * 100)/lba_cnt, i, lba_cnt);
    }
    printf("\nDone\n");
    IN_VERBOSE_MODE = true;
    return((int)i - (int)lba_cnt);
}

int part_copy(disk & src_disk, disk & dst_disk, int pe_idx)
{
    // we need second buffer to get secont partition table
    read_buf_dst  = (unsigned char *) malloc(LBA_IN_BUF * LBA_SIZE);
    assert(read_buf_dst != NULL);
    memset(read_buf_dst, 0, LBA_IN_BUF * LBA_SIZE);

    assert(src_disk.ok());
    assert(dst_disk.ok());
    src_disk.info();
    dst_disk.info();

    int64_t delta_size = dst_disk.size_lba() - src_disk.size_lba();
    DEBUG("The disk size is increased by %ld sectors/lba\n", delta_size);
    assert((!DO_REAL_WRITE) || (delta_size >= 0));

    mbr src_mbr;
    gpt src_gpt;
    pe_array src_pe;

    read_mbr_gpt_entries(src_disk, read_buf, src_mbr, src_gpt, src_pe);


    mbr dst_mbr;
    gpt dst_gpt;
    pe_array dst_pe;

    read_mbr_gpt_entries(dst_disk, read_buf_dst, dst_mbr, dst_gpt, dst_pe);
    printf("%d: Read destination entries done\n", __LINE__);

    src_pe.info(pe_idx);
    dst_pe.info(pe_idx);

    struct GPT_ENTRY *src_part = src_pe[pe_idx];
    struct GPT_ENTRY *dst_part = dst_pe[pe_idx];

    assert(src_part->last_lba - src_part->first_lba == dst_part->last_lba - dst_part->first_lba);
    assert(memcmp(src_part->type_guid, dst_part->type_guid, 16) == 0);

    return copy_lbas(src_disk, dst_disk, src_part->first_lba, dst_part->first_lba,
            src_part->last_lba - src_part->first_lba + 1);
}

#define CMD() (argv[1])
#define ARG(n) (argv[n+2])
#define ARGS (argc-2)
#define eq(a1,a2) strcmp(a1, a2) == 0
#define shift_args() do {argc--;argv=&argv[1]; } while(0)

unsigned char * read_buf = nullptr;
unsigned char * read_buf_dst = nullptr;
off_t   offs = 0;
void init_globals()
{
    read_buf = (unsigned char *) malloc(READ_BUFFER_SIZE);
    assert(read_buf != NULL);
    assert(offs == 0);
    memset(read_buf, 0, READ_BUFFER_SIZE);
}

int main(int argc, char *argv[])
{
    init_globals();

    if (ARGS < 1) {
        print_usage();
        return(EINVAL);
    }

    if (eq(CMD(), "-f")) {
        IN_VERBOSE_MODE = true;
        DO_REAL_WRITE = true;
        shift_args();
    }else if (eq(CMD(), "-v")) {
        IN_VERBOSE_MODE = true;
        shift_args();
    }

    if (eq(CMD(), "di") || eq(CMD(), "disk_info")) {
        if (ARGS != 1) {
            print_usage();
            return(EINVAL);
        }
        char * path = ARG(0);

        disk src_disk(path);
        DEBUG("CMD: %s %s\n", CMD(), ARG(0));
        return disk_info(src_disk);
    } else if (eq(CMD(), "pi") || eq(CMD(), "part_info")) {
        if (ARGS != 2) {
            print_usage();
            return(EINVAL);
        }
        char * disk_path = ARG(0);
        int pe_idx = (int)strtol(ARG(1), NULL, 0);

        disk src_disk(disk_path);
        DEBUG("CMD: %s %s %s\n", CMD(), ARG(0), ARG(1));
        return part_info(src_disk, pe_idx);
    } else if (eq(CMD(), "ct") || eq(CMD(), "copy_table") || eq(CMD(), "copy_partition_table")) {
        if (ARGS != 2) {
            print_usage();
            return(EINVAL);
        }
        disk drive_src(ARG(0));
        disk drive_dst(ARG(1), RDWR());
        DEBUG("CMD: %s %s %s\n", CMD(), ARG(0), ARG(1));
        return copy_tables(drive_src, drive_dst);
    } else if (eq(CMD(), "ep") || eq(CMD(), "expand_partition")) {
        if (ARGS != 3) {
            print_usage();
            return(EINVAL);
        }
        char * disk_path = ARG(0);
        int pe_idx = (int)strtol(ARG(1), NULL, 0);
        uint64_t partition_extra_size = strtol(ARG(2), NULL, 0);

        DEBUG("CMD: %s %s %s %s\n", CMD(), ARG(0), ARG(1), ARG(2));
        disk src_disk(disk_path, RDWR());
        assert(pe_idx >= 0 && pe_idx < 10);
        assert(partition_extra_size > 0);
        return expand_partition(src_disk, pe_idx, partition_extra_size);
    } else if (eq(CMD(), "sp") || eq(CMD(), "shift_partition")) {
        if (ARGS != 3) {
            print_usage();
            return(EINVAL);
        }
        char * disk_path = ARG(0);
        int pe_idx = (int)strtol(ARG(1), NULL, 0);
        uint64_t partition_extra_size = strtol(ARG(2), NULL, 0);

        DEBUG("CMD: %s %s %s %s\n", CMD(), ARG(0), ARG(1), ARG(2));
        disk src_disk(disk_path, RDWR());
        assert(pe_idx >= 0 && pe_idx < 10);
        assert(partition_extra_size > 0);
        return shift_partition(src_disk, pe_idx, partition_extra_size);
    } else if (eq(CMD(), "se") || eq(CMD(), "set_entry")) {
        if (ARGS != 4) {
            print_usage();
            return(EINVAL);
        }
        char * disk_path = ARG(0);
        int pe_idx = (int)strtol(ARG(1), NULL, 0);
        uint64_t first_lba = strtol(ARG(2), NULL, 0);
        uint64_t last_lba = strtol(ARG(3), NULL, 0);

        DEBUG("CMD: %s %s %s %s %s\n", CMD(), ARG(0), ARG(1), ARG(2), ARG(3));
        disk src_disk(disk_path, RDWR());
        return set_entry(src_disk, pe_idx, first_lba, last_lba);
    } else if (eq(CMD(), "guid") || eq(CMD(), "set_part_guid")) {
        if (ARGS != 4) {
            print_usage();
            return(EINVAL);
        }
        char * disk_path = ARG(0);
        int pe_idx = (int)strtol(ARG(1), NULL, 0);
        uint64_t first_8bytes = strtol(ARG(2), NULL, 0);
        uint64_t last_8bytes = strtol(ARG(3), NULL, 0);

        DEBUG("CMD: %s %s %s %s %s\n", CMD(), ARG(0), ARG(1), ARG(2), ARG(3));
        disk src_disk(disk_path, RDWR());
        return set_part_guid(src_disk, pe_idx, first_8bytes, last_8bytes);
   } else if (eq(CMD(), "dd") || eq(CMD(), "part_copy") || eq(CMD(), "part_dd")) {
           if (ARGS != 3) {
               print_usage();
               return(EINVAL);
           }
           disk drive_src(ARG(0));
           disk drive_dst(ARG(1), RDWR());
           int pe_idx = (int)strtol(ARG(2), NULL, 0);
           assert(pe_idx >= 0 && pe_idx < 10);
           return part_copy(drive_src, drive_dst, pe_idx);
    }

    else {
        printf("ARGS: %d, CMD: %s, ARG(0): %s ARG(1):%s\n", ARGS, CMD(), ARG(0), ARG(1));
        print_usage();
        return(EINVAL);
    }
    //DEBUG("%s\n", "THE END!");
    return 0;
}
