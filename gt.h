#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#ifndef GT_H_INCLUDED
extern bool IN_VERBOSE_MODE;
#define DEBUG(format ...) do { if (IN_VERBOSE_MODE) {printf("## " format);} } while(0)

#define LBA_SIZE 512
#define SECTOR_SIZE 512
#define LBA_IN_BUF 256

struct MBR_PE {
    uint8_t status;
    uint8_t chs_start[3];
    uint8_t type;
    uint8_t chs_end[3];
    uint32_t lba_start;
    uint32_t lba_len;
} __attribute__((packed));

struct MBR {
    const char code[0x1be];
    struct MBR_PE pe[4];
    uint16_t status;
} __attribute__((packed));

struct GPT_HEADER {
    uint64_t    signature;
    uint32_t    revision;
    uint32_t    header_size;
    uint32_t    gpt_crc;
    uint32_t    r1;
    uint64_t    current_lba;
    uint64_t    backup_lba;
    uint64_t    first_usable_lba;
    uint64_t    last_usable_lba;
    unsigned char   guid[16];
    uint64_t    pe_lba;     // partition entry (PE) LBA
    uint32_t    pe_total;   // number of PE
    uint32_t    pe_size;    // size of PE
    uint32_t    pe_crc32;
} __attribute__((packed));

enum attr {
    platform_req = 0,
    efi_ignore = 1,
    legacy_bootable = 2,
    read_only = 60,
    shadow_copy = 61,
    hidden = 62,
    no_drive = 63
};

struct GPT_ENTRY {
    uint8_t  type_guid[16];
    uint8_t  unique_guid[16];
    uint64_t first_lba;
    uint64_t last_lba;
    uint64_t attributes;
    uint16_t name[36];
} __attribute__((packed));


#define conv_size(val,div) ((val)/(div))
#define csize_lba(val)  conv_size(val, LBA_SIZE)
#define csize_MB(val)  conv_size(val, 1024*1024)
#define csize_GB(val)  conv_size(val, 1024*1024*1024)

extern uint64_t lba_offs(const void *);

class disk
{
public:
    bool ok() { return (path_ != nullptr) && (fd_ >= 0) && (size_ > 0); };
    int fd() { assert(ok()); return fd_; };
    int operator()() { return fd(); };

    const char * path() { return path_; };
    uint64_t size(uint64_t div=1) { assert(ok()); return size_/div; };
    uint64_t size_lba() {return size(LBA_SIZE);};
    uint64_t size_MB() {return size(1024*1024);};
    uint64_t size_GB() {return size(1024*1024*1024);};
    uint64_t size_TB() {return size_GB()/1024;};
    uint64_t last() {return size_lba()-1; };

    disk(const char *path, int opt = O_RDONLY);
    ~disk() {DEBUG("~disk(%s, %d, %ld GB)\n", path_, fd_, size_GB()); close(fd_); fd_=-1; path_=nullptr; size_=0;};
    void info(bool verbose = IN_VERBOSE_MODE);

private:
    int fd_ = -1;
    const char *path_ = nullptr;
    size_t size_ = 0;
};

class mbr
{
public:
    mbr(struct MBR *loc): loc_(loc) {assert(ok()); DEBUG("mbr(%ld)\n", lba_offs(loc_));};
    mbr(): loc_(nullptr) {DEBUG("mbr()\n");};
    ~mbr() { DEBUG("~mbr(%ld)\n", lba_offs(loc_));};
    void set(struct MBR *l) { loc_ = l; assert(ok()); DEBUG("mbr.set(%ld)\n", lba_offs(loc_));}
    bool ok() { return (loc_ != nullptr) && (loc_->status == 0xAA55) && (loc_->pe[0].type == 0xee); };
    struct MBR_PE * get_pe(int pe_idx);
    struct MBR *operator()();
    void info(bool verbose = IN_VERBOSE_MODE);
private:
    struct MBR *loc_;
};

class gpt
{
public:
    gpt(GPT_HEADER *hdr) : hdr_(hdr) {assert(ok()); DEBUG("gpt(%ld)\n", lba_offs(hdr_));};
    gpt() : hdr_(nullptr) {DEBUG("gpt()\n");};
    ~gpt(){DEBUG("~gpt(%ld)\n", lba_offs(hdr_));};
    bool ok(bool verify_crc = false);
    struct GPT_HEADER *operator()() {assert(ok()); return hdr_; }
    void set(GPT_HEADER *hdr) { hdr_ = hdr; assert(ok()); DEBUG("gpt.set(%ld)\n", lba_offs(hdr_));};
    void set_current_lba(uint64_t c_lba) {assert(ok()); hdr_->current_lba = c_lba; };
    void set_backup_lba(uint64_t b_lba) {assert(ok()); hdr_->backup_lba = b_lba; };
    //void set_first_usable_lba(uint64_t fu_lba) {assert(ok()); hdr_->first_usable_lba = fu_lba; };
    void set_last_usable_lba(uint64_t lu_lba) {assert(ok()); hdr_->last_usable_lba = lu_lba; };
    void set_pe_lba(uint64_t pe_lba) {assert(ok()); hdr_->pe_lba = pe_lba; };
    //void set_pe_total(uint32_t pe_total) {assert(ok()); hdr_->pe_total = pe_total; };
    //void set_pe_size(uint32_t pe_size) {assert(ok()); hdr_->pe_size = pe_size; };
    void set_pe_crc32(uint32_t pe_crc32);
    void update_crc();
    void info(bool verbose = IN_VERBOSE_MODE);
private:
    GPT_HEADER *hdr_;
};

class pe_array
{
public:
    pe_array(struct GPT_ENTRY * pe_start, int pe_cnt, int pe_size);
    pe_array(): pe_start_(nullptr), pe_cnt_(0), pe_size_(0){};
    ~pe_array() { DEBUG("~pe_array(%ld, %d, %d)\n", lba_offs(pe_start_), pe_cnt_, pe_size_); };
    bool ok() { return true; };
    void set(struct GPT_ENTRY * pe_start, int pe_cnt, int pe_size) {   
        pe_start_ = pe_start; pe_cnt_ = pe_cnt; pe_size_ = pe_size; assert(ok()); 
        DEBUG("pe_array.set(%ld)\n", lba_offs(pe_start_));
    }

    struct GPT_ENTRY * operator[](int idx);
    void info(bool verbose = IN_VERBOSE_MODE, int idx = 0);
    uint64_t size_lba() { return ((pe_size_ * pe_cnt_) / LBA_SIZE); };
    uint32_t crc32();
private:
    struct GPT_ENTRY * pe_start_;
    int pe_cnt_;
    int pe_size_;
};

extern unsigned char * read_buf;
extern unsigned char * read_buf_dst;
extern off_t   offs;

extern int print_usage();
extern int pseudo_write(int fd, void *ptr, size_t size, off_t pos, void *base = read_buf, int buf_size = (LBA_IN_BUF * LBA_SIZE));
extern int debug_write(int fd, void *ptr, size_t size, off_t pos, void *base = read_buf, int buf_size = (LBA_IN_BUF * LBA_SIZE));
extern int debug_read(int fd, void *ptr, size_t size, off_t pos, void *base = read_buf, int buf_size = (LBA_IN_BUF * LBA_SIZE));
extern void print_UTF16_str(unsigned char *data, int data_size, const char *start_string, const char *fmt, const char *end_string);

#define PWRITE(f,a,s,p) pseudo_write(f,a,s,p)
#define PWRITEB(f,a,s,p,b,bs) pseudo_write(f,a,s,p,b,bs)
//#define PWRITE(f,a,s,p) debug_write(f,a,s,p)
//#define PWRITEB(f,a,s,p,b) debug_write(f,a,s,p,b)
#define PREAD(f,a,s,p) debug_read(f,a,s,p)
#define PREADB(f,a,s,p,b,bs) debug_read(f,a,s,p,b,bs)

extern uint32_t crc32(const unsigned char *buf, size_t len, uint32_t crc);

extern int disk_info(disk &src_disk);
extern int part_info(disk &src_disk, int idx);
extern int copy_part_table(disk &drive_src, disk &drive_dst);
extern int part_copy(disk & drive_src, disk & drive_dst, int pe_idx, off_t dst_lba_start);


#endif //GT_H_INCLUDED
