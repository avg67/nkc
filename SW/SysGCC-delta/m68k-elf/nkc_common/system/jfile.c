/*
 * JADOS files for newlib (open / read / write / lseek / close / fstat / stat / unlink / rename)
 *
 * JADOS stores files in sectors of 1 KB (FCB.length = number of sectors). The exact length in bytes
 * is kept in the unused FCB / directory field "endbyte" (JADOS preserves it):
 *     bit 15 set:  bits 10..0 = bytes used in the last sector (0..1024)
 *     0:           old JADOS file, all sectors are completely used
 *
 * Text mode (fopen without "b", needs the linker option --wrap=fopen,--wrap=freopen of nkc.mk):
 *     write: '\n' -> CR LF, the file ends with 0x00 (like the JADOS editor / assembler)
 *     read:  CR LF -> '\n', 0x00 = end of the text
 *     ftell() in text mode is only valid as argument for fseek() (like DOS).
 * Binary mode (fopen with "b", open() without O_TEXT) is 1:1.
 *
 * File names: [drive:]NAME.EXT (8.3), converted to upper case (JADOS commands need upper case names).
 * The file functions are only linked if a program uses fopen / freopen (nkc.mk), open() of a file
 * name (with -u _jf_open), stat, remove or rename.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/path.h>
#include "nkc/nkc.h"

#define SEC_SIZE        1024u
/* jdfcb_t is packed (alignment 1): JADOS accesses words -> FCBs on the stack must be even */
#define FCB_ALIGN       __attribute__((aligned(4)))
#define ENDBYTE_VALID   0x8000u

/* open() flag for text mode (newlib for m68k-elf has no O_TEXT / O_BINARY) */
#ifndef O_TEXT
#define O_TEXT          0x20000
#endif

typedef struct {
    jdfcb_t     fcb FCB_ALIGN;  /* first: JADOS needs it word aligned (malloc) */
    uint8_t     buf[SEC_SIZE];  /* sector buffer */
    long        bufsec;         /* sector in buf, -1: none */
    uint16_t    nsec;           /* sectors of the file (FCB.length) */
    uint16_t    nextrec;        /* sector of the next READREC / WRITEREC (JADOS sector pointer) */
    long        pos;            /* byte position */
    long        size;           /* length in bytes */
    uint8_t     dirty;          /* buf has to be written */
    uint8_t     changed;        /* file written: update the length on close */
    uint8_t     text;           /* text mode */
    uint8_t     acc;            /* O_RDONLY / O_WRONLY / O_RDWR */
    uint8_t     append;         /* O_APPEND */
    uint8_t     werr;           /* write error: no further writes (would allocate tracks) */
} JFILE;

/* set by the fopen / freopen wrappers for the following open(): 1 text, 2 binary */
static uint8_t fmode_next;

/* ---------------------------------------------------------------- JADOS calls */
/*
 * All JADOS traps of this file go through jtrap(): the traps change more registers than documented
 * (e.g. SETREC: d6; a pointer held in a2 across OPEN was lost -> stat() wrote to a wrong address).
 * jtrap() tells the compiler that all registers except a5 / a6 / a7 may be changed; a5 / a6 are saved.
 * Result: d0.b (error code), *p_d1 = d1 after the trap (FILEINFO: length).
 */
static uint8_t jtrap(uint8_t nr, const void *a0, void *a1, void *a2, uint32_t d1, uint32_t *p_d1)
{
    register uint32_t r_d0 asm("d0");
    register uint32_t r_d1 asm("d1") = d1;
    register uint32_t r_d7 asm("d7") = nr;
    register const void *r_a0 asm("a0") = a0;
    register void *r_a1 asm("a1") = a1;
    register void *r_a2 asm("a2") = a2;
    asm volatile(
        "movem.l %%a5-%%a6,-(%%sp)\n\t"
        "trap #6\n\t"
        "movem.l (%%sp)+,%%a5-%%a6"
        : "=d"(r_d0), "+d"(r_d1), "+d"(r_d7), "+a"(r_a0), "+a"(r_a1), "+a"(r_a2)
        :
        : "d2", "d3", "d4", "d5", "d6", "a3", "a4", "memory", "cc");
    if (p_d1) *p_d1 = r_d1;
    return (uint8_t)r_d0;
}

#define J_UPPERCAS(name)        jtrap(__uppercas, name, 0, 0, 0, 0)
#define J_FILLFCB(fcb, name)    jtrap(__fillfcb, name, fcb, 0, 0, 0)
#define J_OPEN(fcb)             jtrap(__open, 0, fcb, 0, 0, 0)
#define J_CREATE(fcb)           jtrap(__create, 0, fcb, 0, 0, 0)
#define J_CLOSE(fcb)            jtrap(__close, 0, fcb, 0, 0, 0)
#define J_ERASE(fcb)            jtrap(__erase, 0, fcb, 0, 0, 0)
#define J_SETDTA(fcb, buf)      jtrap(__setdta, buf, fcb, 0, 0, 0)
#define J_READREC(fcb)          jtrap(__readrec, 0, fcb, 0, 0, 0)
#define J_WRITEREC(fcb)         jtrap(__writerec, 0, fcb, 0, 0, 0)
#define J_SETREC(fcb, rec)      jtrap(__setrec, 0, fcb, 0, rec, 0)
#define J_RENAME(fold, fnew)    jtrap(__rename, 0, fold, fnew, 0, 0)

/* FCB for a file name: upper case, 0 if the name is not valid.
 * The FCB is cleared first: FILLFCB does not reset all fields and OPEN uses e.g. the status / directory
 * position of an old FCB at the same address (stat() of one file returned the length of another one). */
static int make_fcb(jdfcb_t *fcb, const char *name)
{
    char n[16];
    size_t i;
    memset(fcb, 0, sizeof(*fcb));
    for (i = 0; name[i] && i < sizeof n - 1; i++) n[i] = toupper((unsigned char)name[i]);
    if (name[i]) return 0;
    n[i] = 0;
    return J_FILLFCB(fcb, n) == 0;
}

static long fcb_size(const jdfcb_t *fcb)
{
    long n = fcb->length;
    if (n == 0) return 0;
    if (fcb->endbyte & ENDBYTE_VALID) return (n - 1) * SEC_SIZE + (fcb->endbyte & 0x7ff);
    return n * SEC_SIZE;
}

/* ---------------------------------------------------------------- sector buffer */

/* position the JADOS sector pointer: only if needed (sequential access without SETREC) */
static void seek_rec(JFILE *f, long s)
{
    if (f->nextrec != s) {
        J_SETREC(&f->fcb, s);                  /* s = nsec: "end of file", positions behind the end */
        f->nextrec = s;
    }
}

/* write the buffer; sectors between the file end and bufsec are filled with zeros */
static int flush(JFILE *f)
{
    if (!f->dirty) return 0;
    if (f->werr) { errno = EIO; return -1; }
    while (1) {
        const long s = f->nsec < f->bufsec ? f->nsec : f->bufsec;
        uint8_t r;
        seek_rec(f, s);
        if (s == f->bufsec) J_SETDTA(&f->fcb, f->buf);
        else {                                             /* gap: zero sector */
            static const uint8_t zero[SEC_SIZE];
            J_SETDTA(&f->fcb, zero);
        }
        r = J_WRITEREC(&f->fcb);
        f->nextrec = s + 1;
        if (r == 5 || r == 0xff) { f->werr = 1; errno = r == 5 ? ENOSPC : EIO; return -1; }
        if (s >= f->nsec) f->nsec = s + 1;
        if (s == f->bufsec) break;
    }
    f->dirty = 0;
    f->changed = 1;
    return 0;
}

/* make sector s the buffer contents */
static int load(JFILE *f, long s)
{
    if (f->bufsec == s) return 0;
    if (flush(f)) return -1;
    if (s < f->nsec) {
        seek_rec(f, s);
        J_SETDTA(&f->fcb, f->buf);
        f->nextrec = s + 1;
        if (J_READREC(&f->fcb) == 0xff) { f->bufsec = -1; errno = EIO; return -1; }
    } else
        memset(f->buf, 0, SEC_SIZE);
    f->bufsec = s;
    return 0;
}

/* raw byte access, -1 = end of file / error */
static int getb(JFILE *f)
{
    if (f->pos >= f->size || load(f, f->pos / SEC_SIZE)) return -1;
    return f->buf[f->pos++ % SEC_SIZE];
}

static int putb(JFILE *f, uint8_t c)
{
    if (load(f, f->pos / SEC_SIZE)) return -1;
    f->buf[f->pos++ % SEC_SIZE] = c;
    f->dirty = 1;
    if (f->pos > f->size) f->size = f->pos;
    return 0;
}

/* ---------------------------------------------------------------- file operations */

static int jf_read(PATH *pp, void *bfr, size_t n)
{
    JFILE *f = pp->file;
    uint8_t *p = bfr;
    size_t i = 0;
    if (f->acc == O_WRONLY) { errno = EBADF; return -1; }
    if (!f->text) {
        while (i < n && f->pos < f->size) {
            long k = SEC_SIZE - f->pos % SEC_SIZE;
            if (k > f->size - f->pos) k = f->size - f->pos;
            if (k > (long)(n - i)) k = n - i;
            if (load(f, f->pos / SEC_SIZE)) return i ? (int)i : -1;
            memcpy(p + i, f->buf + f->pos % SEC_SIZE, k);
            f->pos += k;
            i += k;
        }
        return i;
    }
    while (i < n) {
        int c = getb(f);
        if (c <= 0) {                        /* end of file or 0x00 = end of the text */
            if (c == 0) f->pos = f->size;
            break;
        }
        if (c == CR) {                       /* CR LF -> LF */
            int c2 = getb(f);
            if (c2 == LF) c = LF;
            else if (c2 >= 0) f->pos--;
        }
        p[i++] = c;
    }
    return i;
}

static int jf_write(PATH *pp, const void *bfr, size_t n)
{
    JFILE *f = pp->file;
    const uint8_t *p = bfr;
    size_t i;
    if (f->acc == O_RDONLY) { errno = EBADF; return -1; }
    if (f->werr) { errno = EIO; return -1; }
    if (f->append) f->pos = f->size;
    for (i = 0; i < n; i++) {
        if (f->text && p[i] == LF && putb(f, CR)) break;
        if (!f->text) {                      /* binary: whole blocks within the sector */
            long k = SEC_SIZE - f->pos % SEC_SIZE;
            if (k > (long)(n - i)) k = n - i;
            if (load(f, f->pos / SEC_SIZE)) break;
            memcpy(f->buf + f->pos % SEC_SIZE, p + i, k);
            f->dirty = 1;
            f->pos += k;
            if (f->pos > f->size) f->size = f->pos;
            i += k - 1;
            continue;
        }
        if (putb(f, p[i])) break;
    }
    return i ? (int)i : (n ? -1 : 0);
}

static long jf_lseek(PATH *pp, long off, int whence)
{
    JFILE *f = pp->file;
    long pos = whence == SEEK_SET ? off : whence == SEEK_CUR ? f->pos + off : f->size + off;
    if (pos < 0 || whence < SEEK_SET || whence > SEEK_END) { errno = EINVAL; return -1; }
    f->pos = pos;                            /* behind the end: filled with zeros when written */
    return pos;
}

static long jf_size(PATH *pp)
{
    return ((JFILE *)pp->file)->size;
}

static int jf_close(PATH *pp)
{
    JFILE *f = pp->file;
    int ret = flush(f);
    if (f->text && f->acc != O_RDONLY && f->changed && f->size % SEC_SIZE == 0 && f->size) {
        /* text file ends exactly at a sector end: add a sector with the 0x00 end mark */
        f->bufsec = f->size / SEC_SIZE;
        memset(f->buf, 0, SEC_SIZE);
        f->dirty = 1;
        if (flush(f)) ret = -1;
    }
    if (f->changed) {
        const long last = f->size - (long)(f->nsec ? f->nsec - 1 : 0) * SEC_SIZE;
        f->fcb.endbyte = ENDBYTE_VALID | (f->nsec ? last : 0);
    }
    J_CLOSE(&f->fcb);
    free(f);
    pp->file = NULL;
    pp->fops = NULL;
    return ret;
}

static const struct _fileops jf_ops = { jf_read, jf_write, jf_lseek, jf_close, jf_size };

/* called by open() for names which are no device */
int _jf_open(PATH *pp, const char *name, int flags)
{
    JFILE *f = calloc(1, sizeof(JFILE));
    const uint8_t fmode = fmode_next;
    int exists;
    fmode_next = 0;
    if (!f) { errno = ENOMEM; return -1; }
    if (!make_fcb(&f->fcb, name)) { free(f); errno = ENOENT; return -1; }
    exists = J_OPEN(&f->fcb) == 0;
    if (exists && (flags & O_CREAT) && (flags & O_EXCL)) { J_CLOSE(&f->fcb); free(f); errno = EEXIST; return -1; }
    if (!exists && !(flags & O_CREAT)) { free(f); errno = ENOENT; return -1; }
    if (exists && (flags & O_TRUNC) && (flags & O_ACCMODE) != O_RDONLY) {
        J_CLOSE(&f->fcb);
        make_fcb(&f->fcb, name);
        J_ERASE(&f->fcb);
        exists = 0;
    }
    if (!exists) {
        uint8_t r;
        make_fcb(&f->fcb, name);
        r = J_CREATE(&f->fcb);
        if (r == 5 || r == 6 || r == 0xff) { free(f); errno = r == 0xff ? EIO : ENOSPC; return -1; }
        f->changed = 1;                      /* new file: write the length on close */
    }
    f->nsec = f->fcb.length;
    f->size = fcb_size(&f->fcb);
    f->bufsec = -1;
    f->acc = flags & O_ACCMODE;
    f->append = (flags & O_APPEND) != 0;
    f->text = fmode == 1 || (flags & O_TEXT);
    pp->file = f;
    pp->fops = &jf_ops;
    return 0;
}

/* ---------------------------------------------------------------- name based functions */

int stat(const char *name, struct stat *st)
{
    jdfcb_t fcb FCB_ALIGN;
    memset(st, 0, sizeof *st);
    st->st_nlink = 1;
    if (!strncmp(name, "/dev/", 5) || !strncmp(name, "tty", 3)) {
        st->st_mode = S_IFCHR;
        return 0;
    }
    if (!make_fcb(&fcb, name) || J_OPEN(&fcb)) { errno = ENOENT; return -1; }
    st->st_mode = S_IFREG | 0666;
    st->st_size = fcb_size(&fcb);
    st->st_blksize = SEC_SIZE;
    st->st_blocks = fcb.length * (SEC_SIZE / 512);
    J_CLOSE(&fcb);
    return 0;
}

int unlink(const char *name)
{
    jdfcb_t fcb FCB_ALIGN;
    uint8_t r;
    if (!make_fcb(&fcb, name)) { errno = ENOENT; return -1; }
    r = J_ERASE(&fcb);
    if (r == 0) return 0;
    errno = r == 2 ? ENOENT : EIO;
    return -1;
}

int _rename(const char *oldname, const char *newname)
{
    jdfcb_t fold FCB_ALIGN, fnew FCB_ALIGN;
    uint8_t r;
    if (!make_fcb(&fold, oldname) || !make_fcb(&fnew, newname)) { errno = ENOENT; return -1; }
    r = J_RENAME(&fold, &fnew);
    if (r == 0) return 0;
    errno = r == 2 ? ENOENT : r == 3 ? EEXIST : r == 4 ? EXDEV : EIO;
    return -1;
}

/* ---------------------------------------------------------------- fopen / freopen wrappers */
/* nkc.mk links with --wrap=fopen,--wrap=freopen: the mode "b" selects the binary mode */

FILE *__real_fopen(const char *name, const char *mode);
FILE *__real_freopen(const char *name, const char *mode, FILE *fp);

FILE *__wrap_fopen(const char *name, const char *mode)
{
    FILE *fp;
    fmode_next = strchr(mode, 'b') ? 2 : 1;
    fp = __real_fopen(name, mode);
    fmode_next = 0;
    return fp;
}

FILE *__wrap_freopen(const char *name, const char *mode, FILE *fp)
{
    FILE *r;
    fmode_next = strchr(mode, 'b') ? 2 : 1;
    r = __real_freopen(name, mode, fp);
    fmode_next = 0;
    return r;
}
