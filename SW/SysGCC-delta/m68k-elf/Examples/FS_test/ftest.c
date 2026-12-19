/* test of the ANSI C file functions on JADOS (libnkc jfile.c) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include "nkc/nkc.h"

static int fails, tests;
static FILE *log_f;

static void check(int ok, const char *name)
{
    tests++;
    if (!ok) { fails++; printf("FAIL %s (errno %d)\n", name, errno); }
    if (log_f) fprintf(log_f, "%s %s\n", ok ? "OK  " : "FAIL", name);
}

static unsigned char pat(long i) { return (unsigned char)(i * 7 + 3); }

static long fsize(FILE *f) { long p = ftell(f), s; fseek(f, 0, SEEK_END); s = ftell(f); fseek(f, p, SEEK_SET); return s; }

int main(void)
{
    static unsigned char buf[4096];
    char line[80];
    FILE *f, *g;
    long i, n;
    struct stat st;

    remove("RESULT.TXT"); remove("T1.TXT"); remove("B1.BIN"); remove("B2.BIN"); remove("BIG.BIN");
    remove("F1.TXT"); remove("F2.TXT"); remove("T1K.TXT");
    log_f = fopen("RESULT.TXT", "w");
    check(log_f != NULL, "fopen RESULT.TXT w");

    /* 1. text file write / read */
    f = fopen("t1.txt", "w");                       /* lower case name -> T1.TXT */
    check(f != NULL, "fopen t1.txt w");
    for (i = 1; i <= 3; i++) fprintf(f, "Zeile %ld\n", i);
    check(fclose(f) == 0, "fclose t1");
    f = fopen("T1.TXT", "r");
    check(f != NULL, "fopen T1.TXT r");
    for (i = 1; i <= 3; i++) {
        char exp[20]; sprintf(exp, "Zeile %ld\n", i);
        check(fgets(line, sizeof line, f) && !strcmp(line, exp), "fgets line");
    }
    check(fgets(line, sizeof line, f) == NULL && feof(f), "text eof");
    fclose(f);

    /* 2. binary write / read 3000 bytes */
    for (i = 0; i < 3000; i++) buf[i] = pat(i);
    f = fopen("B1.BIN", "wb");
    check(f && fwrite(buf, 1, 3000, f) == 3000, "fwrite 3000");
    fclose(f);
    memset(buf, 0, sizeof buf);
    f = fopen("B1.BIN", "rb");
    check(f && fread(buf, 1, sizeof buf, f) == 3000, "fread 3000");
    for (i = 0; i < 3000 && buf[i] == pat(i); i++) ;
    check(i == 3000, "binary content");
    check(fsize(f) == 3000, "size 3000 (fseek END / ftell)");

    /* 3. fseek / ftell / fgetc */
    check(fseek(f, 1500, SEEK_SET) == 0 && fgetc(f) == pat(1500), "fseek SET 1500");
    check(fseek(f, -500, SEEK_CUR) == 0 && ftell(f) == 1001 && fgetc(f) == pat(1001), "fseek CUR -500");
    check(fseek(f, -1, SEEK_END) == 0 && fgetc(f) == pat(2999) && fgetc(f) == EOF, "fseek END -1");
    fclose(f);

    /* 4. r+b: overwrite in the middle */
    f = fopen("B1.BIN", "r+b");
    check(f != NULL, "fopen r+b");
    fseek(f, 1020, SEEK_SET);
    memset(line, 0xAA, 10);
    check(fwrite(line, 1, 10, f) == 10, "overwrite 10 at 1020 (sector boundary)");
    fclose(f);
    f = fopen("B1.BIN", "rb");
    n = fread(buf, 1, sizeof buf, f);
    for (i = 0; i < 3000; i++) if (buf[i] != ((i >= 1020 && i < 1030) ? 0xAA : pat(i))) break;
    check(n == 3000 && i == 3000, "content after overwrite");
    fclose(f);

    /* 5. append: new sector (3000 -> 3100), then within the last sector (3100 -> 3110) */
    f = fopen("B1.BIN", "ab");
    for (i = 0; i < 100; i++) fputc('a', f);
    fclose(f);
    check(stat("B1.BIN", &st) == 0 && st.st_size == 3100, "append 100 -> 3100");
    f = fopen("B1.BIN", "ab");
    fwrite("0123456789", 1, 10, f);
    fclose(f);
    check(stat("B1.BIN", &st) == 0 && st.st_size == 3110, "append 10 -> 3110 (same sector)");
    f = fopen("B1.BIN", "rb");
    fseek(f, 3100, SEEK_SET);
    check(fread(line, 1, 20, f) == 10 && !memcmp(line, "0123456789", 10), "appended data");
    fclose(f);

    /* 6. big file over several tracks (25 KB) */
    f = fopen("BIG.BIN", "wb");
    for (i = 0; i < 25000; i++) fputc(pat(i * 3), f);
    check(fclose(f) == 0, "write 25000");
    f = fopen("BIG.BIN", "rb");
    for (i = 0; i < 25000; i++) if (fgetc(f) != pat(i * 3)) break;
    check(i == 25000 && fgetc(f) == EOF, "read 25000");
    check(fseek(f, 21000, SEEK_SET) == 0 && fgetc(f) == pat(21000 * 3), "seek in 3rd track");
    fclose(f);

    /* 7. "w" truncates */
    f = fopen("BIG.BIN", "wb"); fwrite("xyz", 1, 3, f); fclose(f);
    check(stat("BIG.BIN", &st) == 0 && st.st_size == 3, "w truncates to 3");

    /* 8. text file with exactly 1024 bytes (16 lines of 62 chars + CR LF) */
    f = fopen("T1K.TXT", "w");
    for (i = 0; i < 16; i++) fprintf(f, "%02ld:%059d\n", i, 0);
    fclose(f);
    f = fopen("T1K.TXT", "r");
    for (n = 0; fgets(line, sizeof line, f); n++) ;
    check(n == 16, "text 1024 bytes: 16 lines");
    fclose(f);

    /* 9. two files open at the same time */
    f = fopen("F1.TXT", "w"); g = fopen("F2.TXT", "w");
    check(f && g, "two files open");
    for (i = 0; i < 300; i++) { fprintf(f, "f%ld\n", i); fprintf(g, "g%ld\n", i); }
    fclose(f); fclose(g);
    f = fopen("F1.TXT", "r"); g = fopen("F2.TXT", "r");
    for (i = 0; i < 300; i++) {
        char a[20], b[20], ea[20], eb[20];
        sprintf(ea, "f%ld\n", i); sprintf(eb, "g%ld\n", i);
        if (!fgets(a, sizeof a, f) || !fgets(b, sizeof b, g) || strcmp(a, ea) || strcmp(b, eb)) break;
    }
    check(i == 300, "interleaved files");
    fclose(f); fclose(g);

    /* 10. remove / rename / errors */
    check(remove("T1.TXT") == 0, "remove");
    errno = 0;
    check(fopen("T1.TXT", "r") == NULL && errno == ENOENT, "fopen removed -> ENOENT");
    check(remove("T1.TXT") == -1, "remove nonexisting");
    check(rename("B1.BIN", "B2.BIN") == 0, "rename");
    check(fopen("B1.BIN", "rb") == NULL, "old name gone");
    check(stat("B2.BIN", &st) == 0 && st.st_size == 3110, "new name, size 3110");
    check(rename("F1.TXT", "F2.TXT") == -1 && errno == EEXIST, "rename onto existing -> EEXIST");
    check(fopen("NOFILE.XYZ", "r") == NULL, "fopen nonexisting");

    /* 11. JADOS text file (CR LF, 0x00, old length in sectors) from drive C: */
    f = fopen("C:RAWTEST.ASM", "r");
    check(f != NULL, "fopen C:RAWTEST.ASM");
    if (f) {
        long lines = 0, chars = 0, cr = 0; int c;
        while ((c = fgetc(f)) != EOF) { chars++; if (c == '\n') lines++; if (c == '\r' || c == 0) cr++; }
        fclose(f);
        printf("RAWTEST.ASM: %ld lines %ld chars\n", lines, chars);
        if (log_f) fprintf(log_f, "RAWTEST.ASM %ld %ld\n", lines, chars);
        check(lines > 50 && cr == 0, "JADOS text: no CR / 0x00");
    }

    /* 12. w+b: random access on a new, still open file over tracks, gap behind the end */
    remove("RND.BIN");
    f = fopen("RND.BIN", "w+b");
    for (i = 0; i < 15000; i++) fputc(pat(i), f);
    check(fseek(f, 5000, SEEK_SET) == 0 && fgetc(f) == pat(5000), "w+b read back 5000");
    check(fseek(f, 12000, SEEK_SET) == 0 && fgetc(f) == pat(12000), "w+b read back 12000 (2nd track)");
    fseek(f, 10240, SEEK_SET); fputc(0x55, f);
    fseek(f, 14999, SEEK_SET); fputc(0x66, f);
    fseek(f, 20000, SEEK_SET); fputc(0x77, f);                   /* gap 15000..19999 */
    check(ftell(f) == 20001, "w+b ftell after gap");
    fclose(f);
    f = fopen("RND.BIN", "rb");
    n = 0;
    for (i = 0; i < 20001; i++) {
        int c = fgetc(f), e = i == 10240 ? 0x55 : i == 14999 ? 0x66 : i == 20000 ? 0x77 : i >= 15000 ? 0 : pat(i);
        if (c != e) { n++; if (n < 4) printf("RND %ld: %d != %d\n", i, c, e); }
    }
    check(n == 0 && fgetc(f) == EOF, "w+b content / gap zeros");
    fclose(f);
    i = stat("RND.BIN", &st);
    if (i != 0 || st.st_size != 20001) printf("stat RND ret=%ld size=%ld blocks=%ld\n", i, (long)st.st_size, (long)st.st_blocks);
    check(i == 0 && st.st_size == 20001, "w+b size 20001");

    printf("%d tests, %d failed: %s\n", tests, fails, fails ? "FEHLER" : "ALLES OK");
    if (log_f) { fprintf(log_f, "%d tests, %d failed\n", tests, fails); fclose(log_f); }
    return 0;
}
