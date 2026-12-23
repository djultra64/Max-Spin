/* A worker reads the paths MaxSpin.exe set with SetEnvironmentVariableW from an
 * installation folder outside ASCII. CPU only: no window, GPU or game data.
 * djultra64. */
#include "host_windows.h"
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "d3d8_xbox.h"
#include "graphics_settings.h"
#include "graphics_settings_io.h"
void guest_turn_set_code(const void*a,size_t b){(void)a;(void)b;}
void xbox_HostInputFocus(int a){(void)a;}void xbox_HostInputKey(int a,int b){(void)a;(void)b;}
IDirect3DDevice8*xbox_GetD3DDevice(void){return NULL;}
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);failures++;}}while(0)
/* n-tilde is in Windows-1252. The Cyrillic and CJK letters are not, so no
 * conversion from the ANSI code page can bring them back. */
#define FOLDER L"utf8 \u00f1 \u0436 \u65e5"

static int worker(const char *folder)
{
    int failures=0;
    const char *menu=getenv("TOPSPIN_MENU_PC_DIR"),*ini=getenv("TOPSPIN_GRAPHICS_INI");
    CHECK(!getenv("TOPSPIN_UTF8_UNSET"));
    CHECK(menu&&ini);
    if(!menu||!ini)return 1;
    CHECK(!strcmp(menu,folder));
    TopspinGraphicsSettings settings;char error[256]={0};
    CHECK(topspin_graphics_settings_load(ini,&settings,error,sizeof error));
    if(error[0])fprintf(stderr,"graphics.ini: %s\n",error);
    char path[1024];snprintf(path,sizeof path,"%s/graphics.ini",menu);
    FILE *file=fopen(path,"rb");
    CHECK(file);
    if(file)fclose(file);

    const char *empty=getenv("TOPSPIN_UTF8_EMPTY");
    CHECK(empty&&!*empty);
    /* A result outlives later changes; setenv keeps its overwrite rule. */
    CHECK(!setenv("TOPSPIN_UTF8_CHANGE","first",1));
    const char *first=getenv("TOPSPIN_UTF8_CHANGE");
    CHECK(!setenv("TOPSPIN_UTF8_CHANGE","second",1));
    const char *second=getenv("TOPSPIN_UTF8_CHANGE");
    CHECK(first&&second&&!strcmp(first,"first")&&!strcmp(second,"second"));
    CHECK(!setenv("TOPSPIN_UTF8_CHANGE","third",0));
    second=getenv("TOPSPIN_UTF8_CHANGE");
    CHECK(second&&!strcmp(second,"second"));
    return failures?1:0;
}

int wmain(int argc,wchar_t **wide_argv)
{
    int failures=0;
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX); /* inherited by the worker */
    char **argv=topspin_windows_utf8_argv(argc,wide_argv);
    if(!argv)return 2;
    if(argc==2)return worker(argv[1]);

    wchar_t folder[1200],ini[1300],executable[1024],command[2400];
    DWORD length=GetCurrentDirectoryW(1024,folder);
    if(!length||length>=1024)return 2;
    swprintf(folder+length,1200-length,L"/%ls",FOLDER);
    for(wchar_t *c=folder;*c;c++)if(*c==L'\\')*c=L'/';
    swprintf(ini,1300,L"%ls/graphics.ini",folder);
    if(!CreateDirectoryW(folder,NULL))return 2;

    TopspinGraphicsSettings defaults;topspin_graphics_settings_defaults(&defaults);
    char text[1024],error[256];
    FILE *file=_wfopen(ini,L"wb");
    if(!file||!topspin_graphics_settings_format(&defaults,text,sizeof text,error,sizeof error))return 2;
    fputs(text,file);fclose(file);

    CHECK(SetEnvironmentVariableW(L"TOPSPIN_MENU_PC_DIR",folder));
    CHECK(SetEnvironmentVariableW(L"TOPSPIN_GRAPHICS_INI",ini));
    CHECK(SetEnvironmentVariableW(L"TOPSPIN_UTF8_EMPTY",L""));
    CHECK(GetModuleFileNameW(NULL,executable,1024));
    swprintf(command,2400,L"\"%ls\" \"%ls\"",executable,folder);
    STARTUPINFOW startup={.cb=sizeof startup,.dwFlags=STARTF_USESTDHANDLES,
        .hStdInput=GetStdHandle(STD_INPUT_HANDLE),.hStdOutput=GetStdHandle(STD_OUTPUT_HANDLE),
        .hStdError=GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child={0};DWORD status=1;
    CHECK(CreateProcessW(executable,command,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&startup,&child));
    if(child.hProcess){
        CHECK(WaitForSingleObject(child.hProcess,30000)==WAIT_OBJECT_0);
        CHECK(GetExitCodeProcess(child.hProcess,&status)&&status==0);
        CloseHandle(child.hThread);CloseHandle(child.hProcess);
    }
    DeleteFileW(ini);RemoveDirectoryW(folder);
    puts(failures?"utf8_environment FAILED":"utf8_environment passed");
    return failures?1:0;
}
