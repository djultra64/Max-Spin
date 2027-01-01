/*
 * d3d8_vk_cache.c -- the Vulkan device's shader and pipeline cache on disk
 * (d3d8_vk_cache.h says what is kept and how a bad file is treated).
 */
#include "d3d8_vk_cache.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define vkc_getpid()  _getpid()
static int wide(const char *path,wchar_t out[1200])
{
    return MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,out,1200)>0;
}
static int vkc_is_dir(const char *path)
{
    wchar_t w[1200];
    if(!wide(path,w)) return 0;
    DWORD attrs=GetFileAttributesW(w);
    return attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_DIRECTORY);
}
static int vkc_mkdir(const char *path)
{
    wchar_t w[1200];
    if(!wide(path,w)) {errno=EINVAL;return -1;}
    return _wmkdir(w);
}
static FILE *vkc_file(const char *path,int writing)
{
    wchar_t w[1200];
    return wide(path,w)?_wfopen(w,writing?L"wbx":L"rb"):NULL;
}
static int vkc_commit(int ok,const char *temp,const char *path)
{
    wchar_t a[1200],b[1200];
    if(!wide(temp,a)) return 0;
    if(ok && wide(path,b) && MoveFileExW(a,b,MOVEFILE_REPLACE_EXISTING)) return 1;
    DeleteFileW(a);
    return 0;
}
#else
#include <unistd.h>
#define vkc_mkdir(p)  mkdir((p), 0755)
#define vkc_getpid()  getpid()
static int vkc_is_dir(const char *path)
{
    struct stat st;
    return stat(path,&st)==0 && S_ISDIR(st.st_mode);
}
static FILE *vkc_file(const char *path,int writing)
{
    return fopen(path,writing?"wbx":"rb");
}
static int vkc_commit(int ok,const char *temp,const char *path)
{
    if(ok && rename(temp,path)==0) return 1;
    remove(temp);
    return 0;
}
#endif

const char *vkc_environment_dir(void)
{
#ifdef _WIN32
    static char result[1024];
    wchar_t dir[1024];
    SetLastError(ERROR_SUCCESS);
    DWORD n=GetEnvironmentVariableW(L"RECOMP_SHADER_CACHE",dir,1024);
    if(!n) return GetLastError()==ERROR_ENVVAR_NOT_FOUND?NULL:"";
    if(n>=1024 || !WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,dir,-1,
                                        result,sizeof result,NULL,NULL)) return "";
    return result;
#else
    return getenv("RECOMP_SHADER_CACHE");
#endif
}

#define SPV_MAGIC   "XRSPIRV1"
#define PIPE_MAGIC  "XRPIPEC1"
#define PIPE_FORMAT 1u
#define SPV_MAX     (16u << 20)
#define PIPE_MAX    (256u << 20)
#define SPIRV_WORD0 0x07230203u

typedef struct {
    char     magic[8];
    uint64_t seed;
    uint64_t key;           /* the file's name */
    uint64_t check;         /* the text again, hashed from another start: a key collision is a miss */
    uint64_t text_len;
    uint32_t stage, bytes;
    uint64_t payload;       /* hash of the SPIR-V */
} SpvHeader;

typedef struct {
    char      magic[8];
    uint32_t  format, bytes;
    uint64_t  payload;
    VkcDevice dev;
    uint32_t  pad;
} PipeHeader;

static struct {
    int      on;
    uint64_t seed;
    char     dir[1024];
} s;

uint64_t vkc_hash64(const void *p, size_t n, uint64_t h)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}

/* mkdir -p */
static int make_dirs(const char *path)
{
    char buf[1024];
    size_t i, n = strlen(path);
    if (n == 0 || n >= sizeof buf)
        return 0;
    if(vkc_is_dir(path)) return 1;
    memcpy(buf, path, n + 1);
    for (i = 1; i <= n; i++) {
        if (buf[i] == '/' || buf[i] == '\\' || buf[i] == 0) {
            char c = buf[i];
            buf[i] = 0;
            if (vkc_mkdir(buf) != 0 && errno != EEXIST) {
                /* A drive ("C:") or a part we may not create but can enter. */
                if (!vkc_is_dir(buf))
                    return 0;
            }
            buf[i] = c;
        }
    }
    return vkc_is_dir(path);
}

int vkc_open(const char *dir, uint64_t seed)
{
    char sub[1100];

    memset(&s, 0, sizeof s);
    if (!dir || !*dir || strlen(dir) >= sizeof s.dir)
        return 0;
    snprintf(sub, sizeof sub, "%s/spirv", dir);
    if (!make_dirs(sub))
        return 0;
    snprintf(s.dir, sizeof s.dir, "%s", dir);
    s.seed = seed;
    s.on = 1;
    return 1;
}

void vkc_close(void) { memset(&s, 0, sizeof s); }
int vkc_enabled(void) { return s.on; }

/* The whole file, or NULL. */
static void *read_file(const char *path, size_t max, size_t *size)
{
    FILE *f = vkc_file(path,0);
    long n;
    void *p = NULL;

    *size = 0;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && (size_t)n <= max
            && fseek(f, 0, SEEK_SET) == 0 && (p = malloc((size_t)n)) != NULL) {
        if (fread(p, 1, (size_t)n, f) == (size_t)n) {
            *size = (size_t)n;
        } else {
            free(p);
            p = NULL;
        }
    }
    fclose(f);
    return p;
}

void *vkc_match_index(size_t *bytes)
{
    const char *dir=vkc_environment_dir();
    char path[1100];
    *bytes=0;
    if (!dir || !*dir || strlen(dir)>=1024 || !strcmp(dir,"0") || !strcmp(dir,"off")) return NULL;
    snprintf(path,sizeof path,"%s/match-programs.bin",dir);
    return read_file(path,12+1024*(4+136*16),bytes);
}

/* Header and payload to a temporary file, then renamed over `path`. */
static int write_file(const char *path, const void *head, size_t hn, const void *body, size_t bn)
{
    char tmp[1200];
    FILE *f;
    int ok;

    int n = snprintf(tmp, sizeof tmp, "%s.%d.tmp", path, (int)vkc_getpid());
    if (n < 0 || (size_t)n >= sizeof tmp) return 0;
    f = vkc_file(tmp,1);
    if (!f) {
        /* A killed writer can leave this PID's exclusive temporary file. */
        vkc_commit(0, tmp, path);
        f = vkc_file(tmp,1);
        if (!f) return 0;
    }
    ok = fwrite(head, 1, hn, f) == hn && fwrite(body, 1, bn, f) == bn;
    ok = (fclose(f) == 0) && ok;
    return vkc_commit(ok,tmp,path);
}

static uint64_t spv_key(const char *src, size_t len, int stage)
{
    uint8_t st = (uint8_t)(stage ? 1 : 0);
    return vkc_hash64(src, len, vkc_hash64(&st, 1, s.seed));
}

static uint64_t spv_check(const char *src, size_t len)
{
    return vkc_hash64(src, len, s.seed ^ 0x9e3779b97f4a7c15ull);
}

static void spv_path(char *out, size_t n, uint64_t key, int stage)
{
    snprintf(out, n, "%s/spirv/%016llx.%s.spv", s.dir, (unsigned long long)key, stage ? "vs" : "ps");
}

/* Keep the driver cache device-local. This separate file contains only
 * native state descriptors and keys for individually checked modules. */
int vkc_match_path(char *out,size_t capacity)
{
    if (!s.on || !out || !capacity) return 0;
    int n=snprintf(out,capacity,"%s/match-pipelines.bin",s.dir);
    return n>0 && (size_t)n<capacity;
}

void *vkc_match_load(size_t limit,size_t *bytes)
{
    char path[1200];
    *bytes=0;
    return vkc_match_path(path,sizeof path)?read_file(path,limit,bytes):NULL;
}

int vkc_match_store_at(const char *path,const void *data,size_t size)
{
    return path && *path && data && size && write_file(path,data,size,"",0);
}

VkcShaderId vkc_shader_id(const char *src,size_t len,int stage)
{
    return (VkcShaderId){spv_key(src,len,stage),spv_check(src,len),(uint32_t)len,!!stage};
}

uint32_t *vkc_spirv_load(const char *src, size_t len, int stage, size_t *bytes)
{
    *bytes=0;
    if (!s.on || !src || len>UINT32_MAX) return NULL;
    return vkc_spirv_by_id(vkc_shader_id(src,len,stage),bytes);
}

uint32_t *vkc_spirv_by_id(VkcShaderId id, size_t *bytes)
{
    char path[1200];
    SpvHeader h;
    uint8_t *file;
    uint32_t *code;
    size_t n;
    *bytes = 0;
    if (!s.on || id.vertex>1)
        return NULL;
    spv_path(path, sizeof path, id.key, id.vertex);
    file = (uint8_t *)read_file(path, sizeof h + SPV_MAX, &n);
    if (!file)
        return NULL;
    if (n < sizeof h)
        goto bad;
    memcpy(&h, file, sizeof h);
    if (memcmp(h.magic, SPV_MAGIC, 8) || h.seed != s.seed || h.key != id.key
            || h.check != id.check || h.text_len != id.length
            || h.stage != id.vertex || h.bytes < 20 || (h.bytes & 3)
            || n != sizeof h + h.bytes
            || h.payload != vkc_hash64(file + sizeof h, h.bytes, VKC_HASH_SEED))
        goto bad;
    code = (uint32_t *)malloc(h.bytes);
    if (!code)
        goto bad;
    memcpy(code, file + sizeof h, h.bytes);
    free(file);
    if (code[0] != SPIRV_WORD0) {
        free(code);
        return NULL;
    }
    *bytes = h.bytes;
    return code;
bad:
    free(file);
    return NULL;
}

int vkc_spirv_store(const char *src, size_t len, int stage, const uint32_t *code, size_t bytes)
{
    char path[1200];
    SpvHeader h;

    if (!s.on || !src || !code || bytes < 20 || (bytes & 3) || bytes > SPV_MAX || code[0] != SPIRV_WORD0)
        return 0;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, SPV_MAGIC, 8);
    h.seed = s.seed;
    h.key = spv_key(src, len, stage);
    h.check = spv_check(src, len);
    h.text_len = len;
    h.stage = stage ? 1u : 0u;
    h.bytes = (uint32_t)bytes;
    h.payload = vkc_hash64(code, bytes, VKC_HASH_SEED);
    spv_path(path, sizeof path, h.key, stage);
    return write_file(path, &h, sizeof h, code, bytes);
}

/* VkPipelineCacheHeaderVersionOne: headerSize, headerVersion (1), vendorID,
 * deviceID, pipelineCacheUUID[16]; 32 bytes, little-endian as the host is. */
int vkc_pipeline_header_ok(const VkcDevice *dev, const void *data, size_t size)
{
    uint32_t w[4];

    if (!dev || !data || size < 32)
        return 0;
    memcpy(w, data, sizeof w);
    return w[0] >= 32 && w[0] <= size && w[1] == 1u
        && w[2] == dev->vendor_id && w[3] == dev->device_id
        && !memcmp((const uint8_t *)data + 16, dev->uuid, 16);
}

int vkc_pipeline_path(char *out, size_t capacity)
{
    if (!s.on || !out || !capacity) return 0;
    int n = snprintf(out, capacity, "%s/pipelines.bin", s.dir);
    return n > 0 && (size_t)n < capacity;
}

static int same_device(const VkcDevice *a, const VkcDevice *b)
{
    return a->vendor_id == b->vendor_id && a->device_id == b->device_id
        && a->driver_version == b->driver_version && !memcmp(a->uuid, b->uuid, 16);
}

void *vkc_pipeline_load(const VkcDevice *dev, size_t *size)
{
    char path[1200];
    PipeHeader h;
    uint8_t *file, *data;
    size_t n;

    *size = 0;
    if (!dev || !vkc_pipeline_path(path, sizeof path))
        return NULL;
    file = (uint8_t *)read_file(path, sizeof h + PIPE_MAX, &n);
    if (!file)
        return NULL;
    memcpy(&h, file, n < sizeof h ? n : sizeof h);
    if (n < sizeof h || memcmp(h.magic, PIPE_MAGIC, 8) || h.format != PIPE_FORMAT
            || !same_device(&h.dev, dev) || n != sizeof h + h.bytes
            || h.payload != vkc_hash64(file + sizeof h, h.bytes, VKC_HASH_SEED)
            || !vkc_pipeline_header_ok(dev, file + sizeof h, h.bytes)) {
        free(file);
        return NULL;
    }
    data = (uint8_t *)malloc(h.bytes);
    if (data)
        memcpy(data, file + sizeof h, h.bytes);
    free(file);
    if (data)
        *size = h.bytes;
    return data;
}

int vkc_pipeline_store(const VkcDevice *dev, const void *data, size_t size)
{
    char path[1200];
    return vkc_pipeline_path(path, sizeof path) && vkc_pipeline_store_at(path, dev, data, size);
}

int vkc_pipeline_store_at(const char *path, const VkcDevice *dev, const void *data, size_t size)
{
    PipeHeader h;

    if (!path || size > PIPE_MAX || !vkc_pipeline_header_ok(dev, data, size))
        return 0;
    memset(&h, 0, sizeof h);
    memcpy(h.magic, PIPE_MAGIC, 8);
    h.format = PIPE_FORMAT;
    h.bytes = (uint32_t)size;
    h.payload = vkc_hash64(data, size, VKC_HASH_SEED);
    h.dev = *dev;
    return write_file(path, &h, sizeof h, data, size);
}
