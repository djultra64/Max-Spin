/* Native Windows exception/window/path support. Own work: djultra64. */
#define MAX_SPIN_HOST_WINDOWS_IMPLEMENTATION
#define VK_USE_PLATFORM_WIN32_KHR
#include "host_windows.h"
#include <windows.h>
#include <vulkan/vulkan.h>
#include "d3d8_vk.h"
#include "d3d8_xbox.h"
#include <string.h>
#include <wchar.h>
#include <io.h>
#include <errno.h>
#include <stdarg.h>
#include <aclapi.h>
#include <signal.h>
#undef getenv /* the forced include maps it; this file needs the CRT one */
extern void guest_turn_set_code(const void*,size_t);
static HWND drawable;
static HWND presentation_view;
static wchar_t *wide(const char *s) {
 if(!s)return NULL;int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,NULL,0);
 if(!n)return NULL;wchar_t *w=malloc((size_t)n*sizeof*w);if(w&&!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,w,n)){free(w);w=NULL;}return w;
}
FILE *topspin_windows_fopen(const char *p,const char *m) {
 wchar_t *path=wide(p),*mode=wide(m);FILE *f=path&&mode?_wfopen(path,mode):NULL;free(path);free(mode);return f;
}
int topspin_windows_setenv(const char*n,const char*v,int overwrite) {if(!overwrite&&getenv(n))return 0;return _putenv_s(n,v);}
/* A redirected stderr is unbuffered here, and the C runtime then writes it one
 * character at a time: a report of a few lines held its thread for milliseconds.
 * The file itself can also stop a writer, for a tenth of a second when the disk
 * is busy, and the timer, the renderer and the title's threads all write.
 *
 * So stdout and stderr are buffered and lead into a pipe, and two threads of the
 * log's own move the text on: one flushes the buffers ten times a second, the
 * other copies the pipe to the file. They are separate because a flush holds the
 * stream while it writes. A process that ends copies the rest itself. */
enum { LOG_BUFFER = 1 << 16, LOG_PIPE = 1 << 20 };
static HANDLE log_file, log_read;
static SRWLOCK log_lock = SRWLOCK_INIT;     /* the read end and the file */

static void log_copy(void) {
    static char text[LOG_BUFFER];           /* under log_lock */
    DWORD ready, got, put;
    while (PeekNamedPipe(log_read, NULL, 0, NULL, &ready, NULL) && ready &&
           ReadFile(log_read, text, ready < sizeof text ? ready : sizeof text, &got, NULL) && got)
        if (!WriteFile(log_file, text, got, &put, NULL)) break;
}
static DWORD WINAPI log_flusher(LPVOID unused) {
    (void)unused;
    for (;;) {
        Sleep(100);
        fflush(stdout);
        fflush(stderr);
    }
}
static DWORD WINAPI log_writer(LPVOID unused) {
    (void)unused;
    for (;;) {
        Sleep(50);
        AcquireSRWLockExclusive(&log_lock);
        log_copy();
        ReleaseSRWLockExclusive(&log_lock);
    }
}
/* For a failing process, whose other threads still run. */
void topspin_windows_log_flush(void) {
    fflush(stdout);
    fflush(stderr);
    if (!log_read) return;
    AcquireSRWLockExclusive(&log_lock);
    log_copy();
    ReleaseSRWLockExclusive(&log_lock);
}
static void log_abort(int number) {
    (void)number;
    topspin_windows_log_flush();
}
static LONG WINAPI log_failure(EXCEPTION_POINTERS *exception) {
    (void)exception;
    topspin_windows_log_flush();
    return EXCEPTION_CONTINUE_SEARCH;
}
/* Every orderly exit comes here last: the runtime has flushed its streams and
 * this thread is the only one left, so the lock may have died with its owner. */
static void NTAPI log_exit(PVOID module, DWORD reason, PVOID reserved) {
    (void)module;
    (void)reserved;
    if (reason == DLL_PROCESS_DETACH && log_read) log_copy();
}
__attribute__((section(".CRT$XLY"), used)) static const PIMAGE_TLS_CALLBACK log_exit_entry = log_exit;

void topspin_windows_buffer_log(void) {
    HANDLE process = GetCurrentProcess(), output = (HANDLE)_get_osfhandle(2);
    HANDLE file = NULL, read = NULL, write = NULL, flusher = NULL, writer = NULL;
    int pipe = -1;
    /* The launcher gives both streams the same file. */
    const int same = (HANDLE)_get_osfhandle(1) == output;
    if (output == INVALID_HANDLE_VALUE || output == (HANDLE)(intptr_t)-2 ||
        GetFileType(output) == FILE_TYPE_CHAR)
        return;                             /* no log, or a console */
    if (!DuplicateHandle(process, output, process, &file, 0, FALSE, DUPLICATE_SAME_ACCESS)) return;
    if (!CreatePipe(&read, &write, NULL, LOG_PIPE)) goto fail;
    flusher = CreateThread(NULL, 0, log_flusher, NULL, CREATE_SUSPENDED, NULL);
    writer = CreateThread(NULL, 0, log_writer, NULL, CREATE_SUSPENDED, NULL);
    if (!flusher || !writer) goto fail;
    pipe = _open_osfhandle((intptr_t)write, _O_TEXT);
    if (pipe < 0) goto fail;
    write = NULL;                           /* pipe owns it now */
    if (_dup2(pipe, 2)) goto fail;
    log_file = file;
    log_read = read;
    if (same && !_dup2(pipe, 1)) setvbuf(stdout, NULL, _IOFBF, LOG_BUFFER);
    _close(pipe);
    setvbuf(stderr, NULL, _IOFBF, LOG_BUFFER);
    SetThreadDescription(flusher, L"Log flush");
    SetThreadDescription(writer, L"Log writer");
    ResumeThread(flusher);
    ResumeThread(writer);
    CloseHandle(flusher);
    CloseHandle(writer);
    signal(SIGABRT, log_abort);
    SetUnhandledExceptionFilter(log_failure);
    return;
fail:
    if (flusher) { TerminateThread(flusher, 0); CloseHandle(flusher); }
    if (writer) { TerminateThread(writer, 0); CloseHandle(writer); }
    if (pipe >= 0) _close(pipe);
    if (write) CloseHandle(write);
    if (read) CloseHandle(read);
    CloseHandle(file);
}
/* MaxSpin.exe passes the workers their paths as UTF-16. The CRT's getenv answers
 * in the ANSI code page, but argv, the path wrappers and wide() expect UTF-8, so
 * an install folder outside ASCII stopped the title at startup. Intern each
 * distinct value for the life of this worker. Other threads can hold pointers
 * across subsequent reads and changes to the small set of startup options. */
char *topspin_windows_getenv(const char *name) {
    struct entry { struct entry *next; char value[]; };
    static SRWLOCK lock = SRWLOCK_INIT;
    static struct entry *values;
    if (!getenv(name)) return NULL;
    wchar_t *key = wide(name), *current = NULL;
    size_t units = 0;
    if (!key) return NULL;
    int error = _wdupenv_s(&current, &units, key);
    free(key);
    if (error || !current) return NULL;

    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, current, -1, NULL, 0, NULL, NULL);
    struct entry *fresh = bytes ? malloc(sizeof *fresh + (size_t)bytes) : NULL;
    if (!fresh || !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, current, -1,
                                       fresh->value, bytes, NULL, NULL)) {
        free(current);
        free(fresh);
        return NULL;
    }
    free(current);
    AcquireSRWLockExclusive(&lock);
    struct entry *entry = values;
    while (entry && strcmp(entry->value, fresh->value)) entry = entry->next;
    if (!entry) {
        fresh->next = values;
        values = entry = fresh;
        fresh = NULL;
    }
    ReleaseSRWLockExclusive(&lock);
    free(fresh);
    return entry->value;
}
#ifndef TOPSPIN_XBE_NAME
#define TOPSPIN_XBE_NAME "unknown"
#endif
/* Offsets inside this program match its symbols whatever address it loaded at. */
void topspin_windows_backtrace(void) {
 void *frames[24];USHORT count=CaptureStackBackTrace(0,24,frames,NULL);
 uintptr_t base=(uintptr_t)GetModuleHandleW(NULL);DWORD size=0;
 const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)base;
 if(dos->e_magic==IMAGE_DOS_SIGNATURE)size=((const IMAGE_NT_HEADERS64*)(base+dos->e_lfanew))->OptionalHeader.SizeOfImage;
 fprintf(stderr,"[STACK] image=%s module=%p\n",TOPSPIN_XBE_NAME,(void*)base);
 for(USHORT i=0;i<count;i++){
  uintptr_t offset=(uintptr_t)frames[i]-base;
  if(offset<size)fprintf(stderr,"[STACK] %p +%llx\n",frames[i],(unsigned long long)offset);
  else fprintf(stderr,"[STACK] %p outside this program\n",frames[i]);
 }
}
int topspin_windows_register_guest_code(void) {
 const unsigned char *base=(const unsigned char*)GetModuleHandleW(NULL);
 const IMAGE_DOS_HEADER *dos=(const IMAGE_DOS_HEADER*)base;
 if(dos->e_magic!=IMAGE_DOS_SIGNATURE)return 0;
 const IMAGE_NT_HEADERS64 *nt=(const IMAGE_NT_HEADERS64*)(base+dos->e_lfanew);
 if(nt->Signature!=IMAGE_NT_SIGNATURE)return 0;
 const IMAGE_SECTION_HEADER *section=IMAGE_FIRST_SECTION(nt);
 uintptr_t first=UINTPTR_MAX,last=0;
 for(unsigned i=0;i<nt->FileHeader.NumberOfSections;i++)if(section[i].Characteristics&IMAGE_SCN_MEM_EXECUTE){
  uintptr_t lo=(uintptr_t)base+section[i].VirtualAddress,hi=lo+section[i].Misc.VirtualSize;
  if(lo<first)first=lo;if(hi>last)last=hi;
 }
 if(last>first){guest_turn_set_code((const void*)first,last-first);return 1;}
 fputs("[HOST] Missing executable PE sections\n",stderr);return 0;
}
uintptr_t topspin_windows_parent_window(void) {const char *s=getenv("MAX_SPIN_PARENT_HWND");if(!s)return 0;char *end;unsigned long long value=strtoull(s,&end,0);if(!*s||*end||!value||!IsWindow((HWND)(uintptr_t)value)){fputs("[HOST] Invalid parent HWND\n",stderr);exit(2);}return (uintptr_t)value;}
/* Keep one foreground window in the supervisor. Each renderer needs a native
 * target owned by its own process. In particular, FIFO can consistently fail
 * with VK_ERROR_NATIVE_WINDOW_IN_USE_KHR on another process's HWND. */
static LRESULT CALLBACK view_proc(HWND view, UINT message, WPARAM w, LPARAM l)
{
 if(message==WM_ERASEBKGND)return 1;
 if(message==WM_NCHITTEST)return HTTRANSPARENT;
 return DefWindowProcW(view,message,w,l);
}

int topspin_windows_attach_drawable(uintptr_t hwnd,int*w,int*h)
{
 drawable=(HWND)hwnd;
 RECT rect;
 if(!IsWindow(drawable)||!GetClientRect(drawable,&rect))return 0;
 *w=rect.right>0?rect.right:1;
 *h=rect.bottom>0?rect.bottom:1;
 HINSTANCE module=GetModuleHandleW(NULL);
 WNDCLASSW klass={.lpfnWndProc=view_proc,.hInstance=module,.lpszClassName=L"MaxSpinRenderView"};
 if(!RegisterClassW(&klass)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return 0;
 presentation_view=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_NOPARENTNOTIFY,
     klass.lpszClassName,L"",WS_CHILD|WS_VISIBLE|WS_DISABLED,0,0,*w,*h,drawable,NULL,module,NULL);
 if(!presentation_view){
  fprintf(stderr,"[WINDOW] Cannot create a local presentation view, Win32 %lu\n",GetLastError());
  return 0;
 }
 return 1;
}

/* Main-thread only. Resizing the child automatically invalidates the swap
 * chain. Never change the owner's size, focus or z-order on a handoff. */
int topspin_windows_sync_drawable(void)
{
 if(!drawable||!IsWindow(drawable))return 0;
 if(!presentation_view)return 1;
 MSG message;
 while(PeekMessageW(&message,presentation_view,0,0,PM_REMOVE))
  DispatchMessageW(&message);
 RECT parent,client;
 if(!GetClientRect(drawable,&parent)||!GetClientRect(presentation_view,&client))return 0;
 if(parent.right>0&&parent.bottom>0&&
    (parent.right!=client.right||parent.bottom!=client.bottom))
  return SetWindowPos(presentation_view,NULL,0,0,parent.right,parent.bottom,
                      SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOMOVE);
 return 1;
}
static int create_surface(void *instance,void *surface,void *unused) {
 (void)unused;VkWin32SurfaceCreateInfoKHR info={.sType=VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,.hinstance=GetModuleHandleW(NULL),.hwnd=presentation_view?presentation_view:drawable};
 PFN_vkCreateWin32SurfaceKHR create=(PFN_vkCreateWin32SurfaceKHR)vkGetInstanceProcAddr((VkInstance)instance,"vkCreateWin32SurfaceKHR");
 return create&&create((VkInstance)instance,&info,NULL,(VkSurfaceKHR*)surface)==VK_SUCCESS;
}
static void size(int*w,int*h,void*unused)
{
 (void)unused;
 RECT r={0};
 /* A minimized owner leaves the child drawable at its previous size. */
 if(drawable&&!IsIconic(drawable))
  GetClientRect(presentation_view?presentation_view:drawable,&r);
 *w=r.right;*h=r.bottom;
}
void topspin_windows_vulkan_host(D3D8VkHost*host,uintptr_t hwnd) {static const char*extensions[]={"VK_KHR_surface","VK_KHR_win32_surface"};drawable=(HWND)hwnd;memset(host,0,sizeof*host);host->instance_extensions=extensions;host->instance_extension_count=2;host->create_surface=create_surface;host->drawable_size=size;}

int topspin_windows_open(const char*p,int flags,...) {
 wchar_t*w=wide(p);if(!w){errno=EINVAL;return -1;}
 DWORD access=(flags&_O_RDWR)?GENERIC_READ|GENERIC_WRITE:(flags&_O_WRONLY)?GENERIC_WRITE:GENERIC_READ;
 DWORD disposition=(flags&_O_CREAT)?((flags&_O_EXCL)?CREATE_NEW:(flags&_O_TRUNC)?CREATE_ALWAYS:OPEN_ALWAYS):(flags&_O_TRUNC)?TRUNCATE_EXISTING:OPEN_EXISTING;
 HANDLE h=CreateFileW(w,access,FILE_SHARE_READ,NULL,disposition,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT|((flags&O_DIRECTORY)?FILE_FLAG_BACKUP_SEMANTICS:0),NULL);free(w);
 if(h==INVALID_HANDLE_VALUE){errno=GetLastError()==ERROR_FILE_EXISTS?EEXIST:ENOENT;return -1;}
 BY_HANDLE_FILE_INFORMATION info;if(!GetFileInformationByHandle(h,&info)||((info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)||((info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)&&!(flags&O_DIRECTORY)))){CloseHandle(h);errno=EACCES;return -1;}
 int fd=_open_osfhandle((intptr_t)h,(flags&(_O_RDWR|_O_WRONLY|_O_APPEND))|_O_BINARY|_O_NOINHERIT);if(fd<0)CloseHandle(h);return fd;
}

char *topspin_windows_realpath(const char*p,char*out){wchar_t*w=wide(p);if(!w)return NULL;DWORD n=GetFullPathNameW(w,0,NULL,NULL);wchar_t*full=n?calloc(n,sizeof*full):NULL;if(!full||!GetFullPathNameW(w,n,full,NULL)){free(w);free(full);return NULL;}free(w);int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,full,-1,NULL,0,NULL,NULL);if(bytes<=0||bytes>4096){free(full);return NULL;}if(!out)out=malloc((size_t)bytes);if(out)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,full,-1,out,bytes,NULL,NULL);free(full);if(out)for(char*c=out;*c;c++)if(*c=='\\')*c='/';return out;}

char **topspin_windows_utf8_argv(int count,wchar_t**wide_args){char**args=calloc((size_t)count+1,sizeof*args);if(!args)return NULL;for(int i=0;i<count;i++){int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide_args[i],-1,NULL,0,NULL,NULL);if(n<=0||(args[i]=malloc((size_t)n))==NULL||!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,wide_args[i],-1,args[i],n,NULL,NULL))return NULL;}for(int i=1;i<count;i++)for(char*c=args[i];*c;c++)if(*c=='\\')*c='/';return args;}
int topspin_windows_poll_input(void){
 extern void xbox_HostInputFocus(int),xbox_HostInputKey(int,int);
#ifdef TOPSPIN_XBE_NAME
 /* Optional host-thread samples: no guest state writes or default polling. */
 extern void guest_turn_counts(uint64_t*,uint64_t*);
 extern long guest_turn_longest_wait_ms(void);
 extern int guest_turn_probe(char*,size_t,char*,size_t);
 static int trace=-1;static ULONGLONG last;static uint64_t previous_handoffs,previous_sleeps;
 if(trace<0){const char*value=getenv("TOPSPIN_GUEST_TURN_TRACE");trace=value&&!strcmp(value,"1");}
 if(trace){ULONGLONG now=GetTickCount64();if(now-last>=1000){uint64_t handoffs,sleeps;char holder[256];guest_turn_counts(&handoffs,&sleeps);guest_turn_probe(holder,sizeof holder,NULL,0);fprintf(stderr,"[GUEST-TURN] elapsed_ms=%llu handoffs=%llu delta_handoffs=%llu cv_sleeps=%llu delta_cv_sleeps=%llu longest_wait_ms=%ld holder=%s\n",(unsigned long long)(now-last),(unsigned long long)handoffs,(unsigned long long)(handoffs-previous_handoffs),(unsigned long long)sleeps,(unsigned long long)(sleeps-previous_sleeps),guest_turn_longest_wait_ms(),holder);last=now;previous_handoffs=handoffs;previous_sleeps=sleeps;}}
#endif
 static HANDLE quit;static int initialized,was_focused;static unsigned char before[256],held[256];
 if(!initialized){wchar_t name[128];if(GetEnvironmentVariableW(L"MAX_SPIN_QUIT_EVENT",name,128))quit=OpenEventW(SYNCHRONIZE,FALSE,name);initialized=1;}
 if(quit&&WaitForSingleObject(quit,0)==WAIT_OBJECT_0)return 1;
 if(!topspin_windows_sync_drawable())return 1;
 int focus=GetForegroundWindow()==drawable;xbox_HostInputFocus(focus);
 /* A key held across a new image or Alt+Tab is not a new menu action. */
 for(int key=8;key<256;key++){
  unsigned char down=focus&&((GetAsyncKeyState(key)&0x8000)!=0);
  if(!was_focused||!down)held[key]=down;
  if(held[key])down=0;
  if(down!=before[key]){xbox_HostInputKey(key,down);before[key]=down;}
 }
 was_focused=focus;
 return 0;
}

int topspin_windows_fchmod(int fd,int mode){
 if(mode!=0600){errno=ENOSYS;return -1;}HANDLE token=NULL;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return -1;
 DWORD n=0;GetTokenInformation(token,TokenUser,NULL,0,&n);TOKEN_USER*user=malloc(n);int result=-1;
 if(user&&GetTokenInformation(token,TokenUser,user,n,&n)){
  EXPLICIT_ACCESSW access={0};access.grfAccessPermissions=FILE_ALL_ACCESS;access.grfAccessMode=SET_ACCESS;access.grfInheritance=NO_INHERITANCE;access.Trustee.TrusteeForm=TRUSTEE_IS_SID;access.Trustee.TrusteeType=TRUSTEE_IS_USER;access.Trustee.ptstrName=(LPWSTR)user->User.Sid;PACL acl=NULL;
  if(SetEntriesInAclW(1,&access,NULL,&acl)==ERROR_SUCCESS){if(SetSecurityInfo((HANDLE)_get_osfhandle(fd),SE_FILE_OBJECT,DACL_SECURITY_INFORMATION|PROTECTED_DACL_SECURITY_INFORMATION,NULL,NULL,acl,NULL)==ERROR_SUCCESS)result=0;LocalFree(acl);}
 }free(user);CloseHandle(token);if(result)errno=EACCES;return result;
}

static int user_owns_handle(HANDLE h){
 HANDLE token;if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token))return 0;unsigned char user[512],owner[512];DWORD n;int ok=GetTokenInformation(token,TokenUser,user,sizeof user,&n)&&GetTokenInformation(token,TokenOwner,owner,sizeof owner,&n);CloseHandle(token);if(!ok)return 0;
 PSID sid=NULL;PSECURITY_DESCRIPTOR descriptor=NULL;if(GetSecurityInfo(h,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION,&sid,NULL,NULL,NULL,&descriptor)!=ERROR_SUCCESS)return 0;ok=EqualSid(sid,((TOKEN_USER*)user)->User.Sid)||EqualSid(sid,((TOKEN_OWNER*)owner)->Owner);LocalFree(descriptor);return ok;
}
static int file_info(HANDLE h,struct topspin_windows_stat*s){
 BY_HANDLE_FILE_INFORMATION info;if(!GetFileInformationByHandle(h,&info)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)){errno=EACCES;return -1;}
 memset(s,0,sizeof*s);s->st_dev=info.dwVolumeSerialNumber;s->st_ino=((uint64_t)info.nFileIndexHigh<<32)|info.nFileIndexLow;s->st_size=((int64_t)info.nFileSizeHigh<<32)|info.nFileSizeLow;s->st_mode=(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?_S_IFDIR|0700:_S_IFREG|0600;s->st_uid=user_owns_handle(h)?0:1;
 FILE_BASIC_INFO basic;if(!GetFileInformationByHandleEx(h,FileBasicInfo,&basic,sizeof basic)){errno=EIO;return -1;}
 uint64_t m=(uint64_t)basic.LastWriteTime.QuadPart,c=(uint64_t)basic.ChangeTime.QuadPart;
 s->st_mtim.tv_sec=(time_t)(m/10000000);s->st_mtim.tv_nsec=(long)(m%10000000)*100;s->st_ctim.tv_sec=(time_t)(c/10000000);s->st_ctim.tv_nsec=(long)(c%10000000)*100;return 0;
}
int topspin_windows_fstat(int fd,struct topspin_windows_stat*s){return file_info((HANDLE)_get_osfhandle(fd),s);}
int topspin_windows_stat(const char*p,struct topspin_windows_stat*s){wchar_t*w=wide(p);if(!w){errno=EINVAL;return -1;}HANDLE h=CreateFileW(w,FILE_READ_ATTRIBUTES|READ_CONTROL,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_BACKUP_SEMANTICS,NULL);free(w);if(h==INVALID_HANDLE_VALUE){errno=ENOENT;return -1;}int result=file_info(h,s);CloseHandle(h);return result;}
int topspin_windows_lstat(const char*p,struct topspin_windows_stat*s){return topspin_windows_stat(p,s);}
int topspin_windows_openat(int dir,const char*leaf,int flags,...){
 if(!leaf||!leaf[0]||strpbrk(leaf,"/\\:")||!strcmp(leaf,".")||!strcmp(leaf,"..")){errno=EINVAL;return -1;}
 wchar_t base[32768];DWORD n=GetFinalPathNameByHandleW((HANDLE)_get_osfhandle(dir),base,32768,FILE_NAME_NORMALIZED);if(!n||n>=32768)return -1;
 wchar_t*name=wide(leaf);if(!name||n+wcslen(name)+2>=32768){free(name);return -1;}wcscat(base,L"\\");wcscat(base,name);free(name);
 char*utf8;int bytes=WideCharToMultiByte(CP_UTF8,0,base,-1,NULL,0,NULL,NULL);utf8=malloc((size_t)bytes);if(!utf8)return -1;WideCharToMultiByte(CP_UTF8,0,base,-1,utf8,bytes,NULL,NULL);int result=topspin_windows_open(utf8,flags);free(utf8);return result;
}

/* Legacy Media Foundation upload API uses the selected backend device vtable. */
HRESULT d3d8_CreateTextureImpl(UINT w,UINT h,UINT levels,DWORD usage,D3DFORMAT format,IDirect3DTexture8**out){IDirect3DDevice8*device=xbox_GetD3DDevice();if(!device||!out)return E_INVALIDARG;return device->lpVtbl->CreateTexture(device,w,h,levels,usage,format,D3DPOOL_DEFAULT,out);}
