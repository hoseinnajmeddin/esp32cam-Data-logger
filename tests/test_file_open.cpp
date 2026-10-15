#include "file_open.h"
#include <assert.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <string>
int main() {
    char dir[]="./logger-open-XXXXXX";
    assert(mkdtemp(dir));
    std::string path=std::string(dir)+"/1-0001-time_UNKNOWN.open.txt";
    FILE *f=openExclusiveLog(path.c_str());
    assert(f);
    const char payload[]="[SYS]-Time: GPS: 1791975632, NTP:0\r\n";
    assert(fwrite(payload,1,sizeof(payload)-1,f)==sizeof(payload)-1);
    assert(fflush(f)==0); assert(fsync(fileno(f))==0); assert(fclose(f)==0);
    errno=0;
    f=openExclusiveLog(path.c_str());
    assert(!f && errno==EEXIST); // Existing content must remain untouched.
    f=fopen(path.c_str(),"rb"); assert(f);
    char readback[sizeof(payload)]={};
    assert(fread(readback,1,sizeof(payload)-1,f)==sizeof(payload)-1);
    assert(memcmp(readback,payload,sizeof(payload)-1)==0); fclose(f);
    std::string bad=std::string(dir)+"/missing/file.txt";
    errno=0; assert(!openExclusiveLog(bad.c_str())); assert(errno==ENOENT);
    unlink(path.c_str()); rmdir(dir);
    puts("PASS: create/write/sync/readback; refuse overwrite; retain open error");
}
