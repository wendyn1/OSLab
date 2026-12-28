#include <ulib.h>
#include <file.h>
#include <stat.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>

// Run only on a dedicated scratch file prepared in disk0 before building SFS.
static char src[9000], dst[9000];

int main(int argc, char **argv) {
    assert(argc == 2 && !strcmp(argv[1], "scratch8"));
    int fd = open("scratch8", O_RDWR | O_TRUNC);
    assert(fd >= 0);
    for (int i = 0; i < sizeof(src); i++) {
        assert(dst[i] == 0);
        src[i] = (char)(i * 37 + 1);
    }
    assert(write(fd, src, 13) == 13);
    assert(write(fd, src + 13, 8987) == 8987);
    struct stat st;
    assert(fstat(fd, &st) == 0 && st.st_size == sizeof(src));
    assert(seek(fd, 13, LSEEK_SET) == 0);
    assert(read(fd, dst, sizeof(dst)) == 8987);
    assert(!memcmp(src + 13, dst, 8987));
    assert(read(fd, dst, 1) == 0);
    assert(seek(fd, 4093, LSEEK_SET) == 0);
    int pid = fork(), status = -1;
    assert(pid >= 0);
    if (!pid) {
        assert(read(fd, dst, 12) == 12 && !memcmp(src + 4093, dst, 12));
        assert(close(fd) == 0);
        return 0;
    }
    assert(waitpid(pid, &status) == 0 && status == 0);
    assert(fstat(fd, &st) == 0 && st.st_size == sizeof(src));
    assert(close(fd) == 0);
    cprintf("fscheck pass. size=9000 offset=13 EOF=0 fork=ok\n");
    return 0;
}
