#!/usr/bin/env python3
"""CPU-only loading geometry/ABI fixture; original boundaries are explicit doubles. djultra64."""
import argparse,os,pathlib,subprocess,tempfile
root=pathlib.Path(__file__).resolve().parents[2]
# Original Game E19F0 chooses a court/language backdrop, falling back to Load.
# Every filename below comes from the original loading asset inventory.
backdrops=['AcapulcoXXEng00.jpg', 'AcapulcoXXFre00.jpg', 'AcapulcoXXGer00.jpg', 'AdelaideXXEng00.jpg', 'AdelaideXXFre00.jpg', 'AdelaideXXGer00.jpg', 'AlexandrieEng00.jpg', 'AlexandrieFre00.jpg', 'AlexandrieGer00.jpg', 'AntananariEng00.jpg', 'AntananariFre00.jpg', 'AntananariGer00.jpg', 'ArthurAsheEng00.jpg', 'ArthurAsheFre00.jpg', 'ArthurAsheGer00.jpg', 'BuenosAireEng00.jpg', 'BuenosAireFre00.jpg', 'BuenosAireGer00.jpg', 'CapTownXXXEng00.jpg', 'CapTownXXXFre00.jpg', 'CapTownXXXGer00.jpg', 'CasablancaEng00.jpg', 'CasablancaFre00.jpg', 'CasablancaGer00.jpg', 'CincinnatiEng00.jpg', 'CincinnatiFre00.jpg', 'CincinnatiGer00.jpg', 'ColombiaXXEng00.jpg', 'ColombiaXXFre00.jpg', 'ColombiaXXGer00.jpg', 'DubaixxxxxEng00.jpg', 'DubaixxxxxFre00.jpg', 'DubaixxxxxGer00.jpg', 'HamburgxxxEng00.jpg', 'HamburgxxxFre00.jpg', 'HamburgxxxGer00.jpg', 'IndeXXXXXXEng00.jpg', 'IndeXXXXXXFre00.jpg', 'IndeXXXXXXGer00.jpg', 'IndianWellEng00.jpg', 'IndianWellFre00.jpg', 'IndianWellGer00.jpg', 'Indoor10XXEng00.jpg', 'Indoor10XXFre00.jpg', 'Indoor10XXGer00.jpg', 'Indoor11XXEng00.jpg', 'Indoor11XXFre00.jpg', 'Indoor11XXGer00.jpg', 'Indoor12XXEng00.jpg', 'Indoor12XXFre00.jpg', 'Indoor12XXGer00.jpg', 'Indoor13XXEng00.jpg', 'Indoor13XXFre00.jpg', 'Indoor13XXGer00.jpg', 'Indoor14XXEng00.jpg', 'Indoor14XXFre00.jpg', 'Indoor14XXGer00.jpg', 'Indoor15XXEng00.jpg', 'Indoor15XXFre00.jpg', 'Indoor15XXGer00.jpg', 'Indoor16XXEng00.jpg', 'Indoor16XXFre00.jpg', 'Indoor16XXGer00.jpg', 'Indoor1xxxEng00.jpg', 'Indoor1xxxFre00.jpg', 'Indoor1xxxGer00.jpg', 'Indoor2XXXEng00.jpg', 'Indoor2XXXFre00.jpg', 'Indoor2XXXGer00.jpg', 'Indoor3XXXEng00.jpg', 'Indoor3XXXFre00.jpg', 'Indoor3XXXGer00.jpg', 'Indoor4XXXEng00.jpg', 'Indoor4XXXFre00.jpg', 'Indoor4XXXGer00.jpg', 'Indoor5XXXEng00.jpg', 'Indoor5XXXFre00.jpg', 'Indoor5XXXGer00.jpg', 'Indoor6XXXEng00.jpg', 'Indoor6XXXFre00.jpg', 'Indoor6XXXGer00.jpg', 'Indoor7XXXEng00.jpg', 'Indoor7XXXFre00.jpg', 'Indoor7XXXGer00.jpg', 'Indoor8XXXEng00.jpg', 'Indoor8XXXFre00.jpg', 'Indoor8XXXGer00.jpg', 'Indoor9XXXEng00.jpg', 'Indoor9XXXFre00.jpg', 'Indoor9XXXGer00.jpg', 'ItaliaXXXXEng00.jpg', 'ItaliaXXXXFre00.jpg', 'ItaliaXXXXGer00.jpg', 'LisbonnexxEng00.jpg', 'LisbonnexxFre00.jpg', 'LisbonnexxGer00.jpg', 'LoadEng00.jpg', 'LoadFre00.jpg', 'LoadGer00.jpg', 'MiamiXXXXXEng00.jpg', 'MiamiXXXXXFre00.jpg', 'MiamiXXXXXGer00.jpg', 'MonacoXXXXEng00.jpg', 'MonacoXXXXFre00.jpg', 'MonacoXXXXGer00.jpg', 'RodLaverXXEng00.jpg', 'RodLaverXXFre00.jpg', 'RodLaverXXGer00.jpg', 'RollGarrosEng00.jpg', 'RollGarrosFre00.jpg', 'RollGarrosGer00.jpg', 'SeoulxxxxxEng00.jpg', 'SeoulxxxxxFre00.jpg', 'SeoulxxxxxGer00.jpg', 'ShanghaixxEng00.jpg', 'ShanghaixxFre00.jpg', 'ShanghaixxGer00.jpg', 'SingapourxEng00.jpg', 'SingapourxFre00.jpg', 'SingapourxGer00.jpg', 'SydneyxxxxEng00.jpg', 'SydneyxxxxFre00.jpg', 'SydneyxxxxGer00.jpg', 'TashkentxxEng00.jpg', 'TashkentxxFre00.jpg', 'TashkentxxGer00.jpg', 'TennisClubEng00.jpg', 'TennisClubFre00.jpg', 'TennisClubGer00.jpg', 'ValparaProEng00.jpg', 'ValparaProFre00.jpg', 'ValparaProGer00.jpg', 'ValparaTrgEng00.jpg', 'ValparaTrgFre00.jpg', 'ValparaTrgGer00.jpg', 'WimbledonxEng00.jpg', 'WimbledonxFre00.jpg', 'WimbledonxGer00.jpg']
assert 'RodLaverXXEng00.jpg' in backdrops
localized = [
    f'{stem}{language}{index:02}.jpg'
    for stem, count in (('Tip00', 3), ('Tip01', 3), ('Help00', 1), ('Help01', 1))
    for language in ('Eng', 'Fre', 'Ger')
    for index in range(count)
]
routes = {
    # device, JPG caller, Lock caller, Draw caller, wrapped symbols, ownership
    'menu': ('166058', 'a4c0a', 'cc4e5', 'cc62b', '000CCE50', '0015B180', '00161650', 'native'),
    'game': ('1b9438', 'e1ada', '75db5', '75efb', '00138340', '001AE760', '001B4C30', 'game'),
    'playercreator': ('168c68', 'f535a', '75d85', '75ecb', '00112340', '0015DFA0', '00164470', 'native'),
    'career': ('157638', 'd199a', 'ec2c5', 'ec40b', '000E7A90', '0014C980', '00152E50', 'native'),
    'training': ('1c5548', '7418a', '85bd5', '85d1b', '00081E70', '001B7750', '001B7F00', 'selector'),
    'shop': ('153b08', '9f79a', 'e5405', 'e554b', '000E2150', '00148E40', '0014F310', 'native'),
    'online': ('26fa18', '5caea', '499b5', '49afb', '00040E40', '00264D40', '0026B210', 'selector'),
    'boot': ('674d8', '2c51a', '1d145', '1d28b', '0001D130', '0005CA80', '00062D80', 'native'),
}
transition_images = ('career', 'training', 'shop', 'online', 'boot')

c=r'''
#define _GNU_SOURCE
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#endif
#include "loading_layout.h"
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <fenv.h>
_Thread_local uint32_t g_esp,g_ecx,g_eax;
_Thread_local double g_fp_stack[8];_Thread_local int g_fp_top;
ptrdiff_t g_xbox_mem_offset;
static unsigned outercalls,lockcalls,drawcalls,test,phase,nested;
static TopspinLoadingVertex output[4],original[4];
static const char*catalog[]={
@@CATALOG@@
};
enum { FIXED_CASES = 57, JPG_STACK = 0x30000, BOOT_FRAME = 0x30 };
#define CATALOG (sizeof catalog/sizeof catalog[0])
static int backed(void){return ((PLAYERCREATOR||TRANSITION)&&test==0)
    ||(test>=16&&test<=23)||test==28||test>=48;}
static uint32_t rd(uint32_t p){uint32_t v;memcpy(&v,(void*)(g_xbox_mem_offset+p),4);return v;}
static void put(uint32_t p,uint32_t v){memcpy((void*)(g_xbox_mem_offset+p),&v,4);}
int GETTER(const char*label,uint32_t out[2]){assert(!strcmp(label,LABEL));out[0]=test==28?640:1280;out[1]=test==28?480:720;return test!=1&&!(test==36&&phase);}
#if BASELINE
#undef OUTER
#undef LOCK
#undef DRAW
#define OUTER REAL_OUTER
#define LOCK REAL_LOCK
#define DRAW REAL_DRAW
#else
extern void OUTER(void);
extern void LOCK(void);
extern void DRAW(void);
#endif
void REAL_LOCK(void){lockcalls++;g_eax=test==6?0xfffffff0:test==24?0x800a0000:0x80090000;g_esp+=12;}
void REAL_DRAW(void){
 drawcalls++;assert(rd(g_esp+4)==(test==8?6u:7u));assert(rd(g_esp+8)==(test==30?1u:0u));assert(rd(g_esp+12)==4);
 memcpy(output,(void*)(g_xbox_mem_offset+0x80090000),sizeof output);g_esp+=16;g_eax=77;
}
void REAL_OUTER(void){
 outercalls++;uint32_t entry=g_esp;
 if(test==37&&!nested){nested=1;OUTER();assert(output[1].x==640&&output[2].y==480);nested=0;}
 /* Original allocation stays140 bytes: the hook must not grow it. */
 put(0x80000,test==5?0:0x1000001);put(0x80004,0x90000);put(0x80008,0x12345678);
 put(entry-100,LOCK_CALLER+(test==31));put(entry-96,0x80000);put(entry-92,test==32?1:0);g_esp=entry-100;
 LOCK();
 int rounding=fegetround();if(test==35)fesetround(FE_TONEAREST);
 float w=backed()?1024:640,h=backed()?512:480;
 if(test==23){w=640;h=480;}
 for(unsigned i=0;i<4;i++)original[i]=(TopspinLoadingVertex){(i==0||i==3)?0:w,i<2?0:h,1,1,0xffffffff,
   (i==0||i==3)?0.5f/(backed()?1024:640):(w-.5f)/(backed()?1024:640),
   i<2?0.5f/(backed()?512:480):(h-.5f)/(backed()?512:480)};
 fesetround(rounding);
 if(test==38){uint32_t snan=0x7f800001;memcpy(&original[0].x,&snan,4);}
 if(test==7)original[0].x=1;
 if(test==19)original[0].u=original[3].u=.01f;
 if(test==22)original[1].x=2048;
 if(test==33)put(0x70ed8,640); /* target changed during original setup */
 if(test==34)put(0x80004,0xa0000); /* lock's resource changed */
 memcpy((void*)(g_xbox_mem_offset+0x80090000),original,sizeof original);
 memset((void*)(g_xbox_mem_offset+0x80090070),0xab,28);
 /* Original SetStreamSource increments the bound-resource reference at
  * Game1AB170/Menu157B90 before this exact draw. */
 put(0x80000,rd(0x80000)+0x80000);
 if(test==45)put(0x80000,0x01000001); /* unbound */
 if(test==46)put(0x80000,0x02080001); /* another resource type */
 if(test==47)put(0x80000,0x01080002); /* changed ownership */
 phase=1;
 put(entry-100,DRAW_CALLER+(test==29));put(entry-96,test==8?6:7);put(entry-92,test==30?1:0);put(entry-88,4);g_esp=entry-100;
 uint32_t args[4];memcpy(args,(void*)(g_xbox_mem_offset+g_esp),16);
 DRAW();
 assert(!memcmp(args,(void*)(g_xbox_mem_offset+entry-100),16));
 for(unsigned i=0;i<28;i++)assert(*(unsigned char*)(g_xbox_mem_offset+0x80090070+i)==0xab);
 assert(rd(0x80008)==0x12345678); /* opaque resource bytes */
 g_esp=entry+(BOOT?28u:4u);g_ecx=0x12345;g_eax=0x67890;g_fp_top=3;g_fp_stack[0]=1.25;
}
int main(void){
#ifdef _WIN32
 unsigned char*ram=VirtualAlloc(NULL,0x84000000ull,MEM_RESERVE,PAGE_NOACCESS);
 assert(ram);
 assert(VirtualAlloc(ram,0x4000000,MEM_COMMIT,PAGE_READWRITE)==ram);
 assert(VirtualAlloc(ram+0x80000000ull,0x4000000,MEM_COMMIT,PAGE_READWRITE)==ram+0x80000000ull);
#else
 unsigned char*ram=mmap(NULL,0x84000000ull,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
 assert(ram!=MAP_FAILED);
 assert(!mprotect(ram,0x4000000,PROT_READ|PROT_WRITE));
 assert(!mprotect(ram+0x80000000ull,0x4000000,PROT_READ|PROT_WRITE));
#endif
 g_xbox_mem_offset=(ptrdiff_t)ram;
 for(test=0;test<FIXED_CASES+CATALOG;test++){
  if(!BOOT&&test>=54&&test<FIXED_CASES)continue;
  memset(ram,0,0x400000);outercalls=lockcalls=drawcalls=phase=nested=0;
#ifdef _WIN32
  assert(!_putenv_s("TOPSPIN_LOADING_LAYOUT",test==9?"0":"1"));
#else
  assert(!setenv("TOPSPIN_LOADING_LAYOUT",test==9?"0":"1",1));
#endif
  put(0x30000,CALLER+(test==2));put(0x30004,test==26?0x30018:0x30014);
  put(DEVICE,0x70000);put(0x70ed8,1280);put(0x70edc,720);put(0x70ee4,0x3f800000);
  put(0x719f4,0xa0000);put(0x71a04,0xa0000);put(0x71a08,0xa0000);put(0xa000c,0x1128);put(0xa0010,(719u<<12)|1279u);
  if(test==10||test==20)put(0x70ed8,640);
  if(test==11)put(0xa0010,(719u<<12)|639u);
  if(test==12)put(0x71a08,0x3ffffff);
  if(test==13){put(0xa0010,0);put(0xa000c,(10u<<20)|(10u<<24));}
  if(test==14)put(0x70edc,480);
  if(test==15)put(0x70ed0,10);
  if(test==25)put(0xa0010,(1079u<<12)|1919u); /* larger logical target is not raster density */
  if(test==27)put(0x70ee4,0); /* altered depth clip */
  if(test==28){ /* original 4:3 viewport and attachment */
   put(0x70ed8,640);put(0x70edc,480);put(0xa0010,(479u<<12)|639u);
  }
  put(0x30014,0x60000);put(0x30018,test==3?800:640);put(0x3001c,480);
  if(backed()){put(0x30018,test==17?2048:1024);put(0x3001c,test==18?1024:512);}
  const char*path=(test==4||test==21)?"d:\\Media\\Loadings\\Tip00Eng00.jpg":"d:\\Media\\Loadings\\LoadEng00.jpg";
  if(test==39)path="d:\\Media\\Loadings\\RodLaverXXEng00.jpg";
  if(test==40)path="d:\\Media\\Loadings\\RodLaverXXEng01.jpg";
  if(test==41)path="d:\\Media\\Loadings\\UnknownXXEng00.jpg";
  if(test==42)path="d:\\Media\\Otherxxx\\RodLaverXXEng00.jpg";
  if(test==43)path="d:\\Media\\Loadings\\Help00Eng00.jpg";
  if(test==44)path="d:\\Media\\Loadings\\RodLaverXXSpa00.jpg";
  if(test==48)path="d:\\Media\\Loadings\\Tip00Eng02.jpg";
  if(test==49)path="d:\\Media\\Loadings\\Tip01Ger03.jpg";
  if(test==50)path="d:\\Media\\Loadings\\Help00Eng01.jpg";
  if(test==51)path="d:\\Media\\Loadings\\Tip02Eng00.jpg";
  if(test==52)path="d:\\Media\\Loadings\\Tip00Eng02.jpeg";
  if(test>=FIXED_CASES)path=catalog[test-FIXED_CASES];
  memcpy(ram+0x30028,path,strlen(path)+1);
  if(test==53)memset(ram+0x30028,'x',64);
  uint32_t entry=JPG_STACK;
  if(BOOT){
   entry-=BOOT_FRAME;
   put(entry,test==54?0x2f592u:0x2f591u);
   put(entry+4,test==55?0x3001cu:rd(JPG_STACK+4));
   if(test==56)entry=0x3fffffcu; /* writer frame outside low RAM */
  }
  g_esp=entry;g_ecx=0x40000;g_eax=0;g_fp_top=1;g_fp_stack[0]=.5;g_fp_stack[7]=7.125;fesetround(FE_DOWNWARD);feclearexcept(FE_ALL_EXCEPT);
  OUTER();
  assert(outercalls==(test==37?2u:1u)&&lockcalls==outercalls&&drawcalls==outercalls);
  assert(g_esp==entry+(BOOT?28u:4u)&&g_ecx==0x12345&&g_eax==0x67890&&g_fp_top==3&&g_fp_stack[0]==1.25&&g_fp_stack[7]==7.125&&fegetround()==FE_DOWNWARD);
  int catalog_case=test>=FIXED_CASES;
  int jpg_case=(test==4||test==21||test==43||test==48);
  if(test==0||test==16||test==23||test==35||test==37
     ||((GAME||TRANSITION)&&test==39)||(TRANSITION&&jpg_case)
     ||(catalog_case&&(TRANSITION||GAME||!strcmp(path,"d:\\Media\\Loadings\\LoadEng00.jpg")))){
   if(output[1].x!=1280||output[2].y!=720){fprintf(stderr,"%s missing stretch test%u: %gx%g\n",LABEL,test,output[1].x,output[2].y);return 1;}
   for(unsigned i=0;i<4;i++){
    assert(output[i].x==((i==0||i==3)?0:1280)&&output[i].y==(i<2?0:720));
    unsigned bw=backed()?1024:640,bh=backed()?512:480;
    assert(output[i].u==((i==0||i==3)?.5f/bw:639.5f/bw));assert(output[i].v==(i<2?.5f/bh:479.5f/bh));
    assert(output[i].z==original[i].z&&output[i].rhw==original[i].rhw&&output[i].color==original[i].color);
   }
   /* SDK136 fixedshader normalizes by logical1280x720; raster density is separate.
    * Original normalized ball(.875,.8425) and stretched image anchors coincide
    * at each raster setting (through 2160p SSAA2x2). */
   const unsigned raster[][2]={{1280,720},{1600,900},{1920,1080},{2560,1440},{3200,1800},{3840,2160},
                               {5120,2880},{6400,3600},{7680,4320}};
   for(unsigned j=0;j<sizeof raster/sizeof *raster;j++){double clipx=output[1].x/1280.*2-1,clipy=1-output[2].y/720.*2;
    assert((clipx+1)*.5*raster[j][0]==raster[j][0]);assert((1-clipy)*.5*raster[j][1]==raster[j][1]);
    double ball_x=(560./640)*(output[1].x/1280.)*raster[j][0];
    double ball_y=(404.4/480)*(output[2].y/720.)*raster[j][1];
    assert(ball_x==.875*raster[j][0]);assert(ball_y>.84249*raster[j][1]&&ball_y<.84251*raster[j][1]);
   }
  }else assert(!memcmp(output,original,sizeof original));
 }
 printf("%s loading:%zu scope/UV/alias/clip/failure cases, four vertices, original draw/ABI and 720/900/1080/1440/1800/2160/2880/3600/4320 raster mapping PASS\n",LABEL,FIXED_CASES+CATALOG-(BOOT?0u:3u));
#ifdef _WIN32
 assert(VirtualFree(ram,0,MEM_RELEASE));
#else
 assert(!munmap(ram,0x84000000ull));
#endif
 return 0;
}
'''
parser = argparse.ArgumentParser()
parser.add_argument('--baseline', action='store_true')
parser.add_argument('--cc', default='cc')
images = tuple(routes)
parser.add_argument('--image', choices=images)
args = parser.parse_args()

with tempfile.TemporaryDirectory(prefix='topspin-loading-layout-') as directory:
    temporary = pathlib.Path(directory)
    fixture = temporary / 'test.c'
    for name in (args.image,) if args.image else images:
        binary = temporary / (name + ('.exe' if os.name == 'nt' else ''))
        stock_jpgs = backdrops + (localized if name in transition_images else [])
        paths = '\n'.join(f' "d:\\\\Media\\\\Loadings\\\\{filename}",' for filename in stock_jpgs)
        fixture.write_text(c.replace('@@CATALOG@@', paths))
        device, caller, lock_caller, draw_caller, outer, lock, draw, owner = routes[name]
        defines = {
            'GAME': int(name == 'game'),
            'PLAYERCREATOR': int(name == 'playercreator'),
            'BOOT': int(name == 'boot'),
            'TRANSITION': int(name in transition_images),
            'BASELINE': int(args.baseline),
            'LABEL': f'"{name.upper()}"',
            'DEVICE': f'0x{device}u',
            'CALLER': f'0x{caller}u',
            'LOCK_CALLER': f'0x{lock_caller}u',
            'DRAW_CALLER': f'0x{draw_caller}u',
            'GETTER': f'topspin_{owner}_video_selected_size',
        }
        for role, symbol in zip(('OUTER', 'LOCK', 'DRAW'), (outer, lock, draw)):
            defines[role] = f'__wrap_sub_{symbol}'
            defines['REAL_' + role] = f'__real_sub_{symbol}'
        cmd = [args.cc, '-std=c11', '-D_POSIX_C_SOURCE=200809L',
               *(f'-D{key}={value}' for key, value in defines.items()),
               '-O1', '-Wall', '-Wextra', '-Werror',
               '-I' + str(root / 'native-linux/src'), str(fixture)]
        if not args.baseline:
            cmd += [str(root / 'native-linux/src/loading_layout.c'),
                    str(root / f'native-linux/src/{name}_loading_hooks.c')]
        subprocess.run(cmd + ['-lm', '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
