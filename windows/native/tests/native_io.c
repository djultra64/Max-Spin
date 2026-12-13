#include "host_windows.h"
#include <windows.h>
#include <io.h>
#include <stdlib.h>
#include <errno.h>
#include "d3d8_xbox.h"
#include "sprite_ui_admission.h"
void guest_turn_set_code(const void*a,size_t b){(void)a;(void)b;}
void xbox_HostInputFocus(int a){(void)a;}void xbox_HostInputKey(int a,int b){(void)a;(void)b;}
IDirect3DDevice8*xbox_GetD3DDevice(void){return NULL;}
static const void*map(void*u,uint32_t a,size_t n){(void)u;(void)a;(void)n;return NULL;}

static int check_cache(const char *root)
{
    int dir=open(root,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
    if(dir<0) {
        fprintf(stderr,"cache open failed errno=%d winerr=%lu\n",errno,(unsigned long)GetLastError());
        return 1;
    }
    struct stat info;
    if(fstat(dir,&info)!=0) {
        close(dir);
        return 1;
    }
    const char *names[]={"pc_cross.xpr","readystart.xpr","shop_slider.xpr"};
    for(size_t i=0;i<sizeof names/sizeof names[0];++i) {
        int f=openat(dir,names[i],O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);
        unsigned char data[4];
        int ok=f>=0 && fstat(f,&info)==0 && info.st_size>=4 && read(f,data,4)==4;
        if(f>=0) close(f);
        if(!ok) {
            fprintf(stderr,"Cannot read menu sprite %s\n",names[i]);
            close(dir);
            return 1;
        }
        printf("file=%s size=%lld first=%02x%02x%02x%02x\n",names[i],(long long)info.st_size,
               data[0],data[1],data[2],data[3]);
    }
    close(dir);
    int admitted=sxui_configure(root,"menu",map,NULL);
    printf("admission=%d\n",admitted);
    return admitted?0:1;
}

int wmain(int argc,wchar_t **wide_argv)
{
    if(argc!=2) return 2;
    /* Use the title's UTF-16 entry point even on non-UTF-8 desktops. */
    char **argv=topspin_windows_utf8_argv(argc,wide_argv);
    if(!argv) return 2;
    int result=check_cache(argv[1]);
    for(int i=0;i<argc;++i) free(argv[i]);
    free(argv);
    return result;
}
