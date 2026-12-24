// Test-only PID 1 for the disposable QEMU guest in compare_storage.py.
// Uses the same 512 KiB chunks and IEEE CRC-32 implementation as afs_jobs.h.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdint.h>

typedef uint8_t B;
typedef uint32_t U;
typedef uint64_t L;
#include "../afs_crc.h"

enum { CHUNK=512*1024, SIZE=96*1024*1024 };
static B data[CHUNK],residency[SIZE/4096];

static void require(int ok,int line) {
    if (!ok) {
        dprintf(1,"APTEST ERROR %d %d\n",line,errno);
        reboot(RB_POWER_OFF);
        _exit(1);
    }
}
#define REQUIRE(expr) require((expr),__LINE__)

static void event(const char *msg) {
    REQUIRE(dprintf(1,"APTEST %s\n",msg)>0);
}

static void start(void) {
    char input[2];
    REQUIRE(read(0,input,sizeof(input))==2 && !memcmp(input,"x\n",2));
}

int main(void) {
    // Refuse to touch anything outside the special initramfs.
    if (getpid()!=1 || access("/apertum-comparison",F_OK)!=0) return 2;
    REQUIRE(mount("devtmpfs","/dev","devtmpfs",0,NULL)==0);
    for (int i=0;i<1000 && access("/dev/nvme0n1",F_OK);i++) usleep(10000);
    REQUIRE(mount("/dev/nvme0n1","/work","ext4",MS_NOATIME|MS_NODEV|MS_NOSUID|MS_NOEXEC,NULL)==0);
    int dir=open("/work",O_RDONLY|O_DIRECTORY);
    REQUIRE(dir>=0);
    event("WRITE");
    start();
    int fd=openat(dir,"first",O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
    REQUIRE(fd>=0);
    memset(data,'z',sizeof(data));
    U expected=0;
    for (int pos=0;pos<SIZE;pos+=CHUNK) {
        expected=crcMore(expected,data,CHUNK);
        REQUIRE(write(fd,data,CHUNK)==CHUNK);
    }
    REQUIRE(fsync(fd)==0 && fsync(dir)==0);
    event("WRITTEN");
    REQUIRE(posix_fadvise(fd,0,SIZE,POSIX_FADV_DONTNEED)==0);
    void *p=mmap(NULL,SIZE,PROT_READ,MAP_PRIVATE,fd,0);
    REQUIRE(p!=MAP_FAILED && sysconf(_SC_PAGESIZE)==4096);
    REQUIRE(mincore(p,SIZE,residency)==0);
    for (size_t i=0;i<sizeof(residency);i++) REQUIRE(!(residency[i]&1));
    REQUIRE(!munmap(p,SIZE) && !close(fd));
    memset(data,0,sizeof(data));
    event("READ");
    start();
    fd=openat(dir,"first",O_RDONLY|O_NOFOLLOW);
    REQUIRE(fd>=0);
    U actual=0;
    for (int pos=0;pos<SIZE;pos+=CHUNK) {
        REQUIRE(read(fd,data,CHUNK)==CHUNK);
        actual=crcMore(actual,data,CHUNK);
    }
    REQUIRE(read(fd,data,1)==0 && close(fd)==0 && actual==expected);
    REQUIRE(dprintf(1,"APTEST VERIFIED %08x\n",actual)>0);
    REQUIRE(close(dir)==0 && umount("/work")==0);
    event("DONE");
    reboot(RB_POWER_OFF);
    return 1;
}
