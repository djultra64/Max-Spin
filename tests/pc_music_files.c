/* Streaming music through the platform path resolver and native file API.
 * Only isolated, temporary directories are passed to this program. djultra64. */
#include "kernel/kernel.h"
#include <stdio.h>
#include <string.h>

#define CHECK(c) do { if(!(c)) {fprintf(stderr,"line %d: %s failed\n",__LINE__,#c); return 1;} } while(0)
void xbox_log(int level,const char *category,const char *format,...)
{ (void)level; (void)category; (void)format; }
const char *xbox_LookupSymbolicLink(const char *link) { (void)link; return NULL; }
void xbox_AnchorNoteOpen(const char *path) { (void)path; }
void xbox_KernelTrail(int calls) { (void)calls; }
#ifdef _WIN32
#include "material_save_transaction_windows.h"
int xbox_save_path_transaction_windows(WCHAR *path,size_t capacity)
{ (void)path; (void)capacity; return 1; }
int xbox_save_mutation_transaction_windows(HANDLE file,const WCHAR *path)
{ (void)file; (void)path; return 1; }
int xbox_save_opened_transaction_windows(HANDLE file,const WCHAR *path)
{ (void)file; (void)path; return 1; }
void xbox_save_closed_transaction_windows(HANDLE file) { (void)file; }
void xbox_save_failed_transaction_windows(void) {}
#endif

static int stream(const char *prefix,const char *bank)
{
    char path[256],host[256];
    snprintf(path,sizeof path,"%sMedia\\Sounds\\Data\\%s",prefix,bank);
    snprintf(host,sizeof host,"game/Media/Sounds/Data/%s",bank);
    FILE *reference=fopen(host,"rb");
    CHECK(reference);
    XBOX_ANSI_STRING name={(USHORT)strlen(path),(USHORT)(strlen(path)+1),path};
    XBOX_OBJECT_ATTRIBUTES oa={NULL,&name,0};
    XBOX_IO_STATUS_BLOCK io={0};
    HANDLE file=NULL;
    ULONG access=XBOX_GENERIC_READ|XBOX_SYNCHRONIZE|XBOX_FILE_READ_ATTRIBUTES;
    ULONG options=XBOX_FILE_NON_DIRECTORY_FILE|XBOX_FILE_NO_INTERMEDIATE_BUFFERING;
    CHECK(xbox_NtCreateFile(&file,access,&oa,&io,NULL,XBOX_FILE_ATTRIBUTE_NORMAL,
                           FILE_SHARE_READ,XBOX_FILE_OPEN,options)==STATUS_SUCCESS);
    /* Reproduce the 2 KiB initial read, then intentionally split sectors. */
    unsigned char expected[32767],data[32768];
    size_t total=0;
    for(;;) {
        size_t length=fread(expected,1,total?sizeof expected:2048,reference);
        if(!length)break;
        LARGE_INTEGER offset={.QuadPart=(long long)total};
        NTSTATUS status=xbox_NtReadFile(file,NULL,NULL,NULL,&io,data+1,(ULONG)length,&offset);
        CHECK(status==STATUS_SUCCESS && io.Status==STATUS_SUCCESS && io.Information==length);
        CHECK(!memcmp(data+1,expected,length));
        total+=length;
    }
    CHECK(total>2048 && feof(reference) && !ferror(reference));
    CHECK(xbox_NtClose(file)==STATUS_SUCCESS);
    CHECK(fclose(reference)==0);
    printf("PASS %s%s bytes=%zu\n",prefix,bank,total);
    return 0;
}

int main(void)
{
    const char *names[]={"Music Menu.xwb","Music WorldMap.xwb","MusicOnLine-Win.xwb",
                         "Music Salon.xwb","MusicPlyrCreate.xwb"};
    xbox_path_init("game","state");
    for(unsigned i=0;i<sizeof names/sizeof *names;++i) {
        CHECK(!stream("d:\\",names[i]));
        CHECK(!stream("\\Device\\CdRom0\\",names[i]));
    }
    return 0;
}
