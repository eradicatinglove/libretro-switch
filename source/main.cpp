// SPDX-License-Identifier: MIT
// Minimal libretro frontend for Switch 1 (libnx) / Switch 2 (libounce via kaiHEN).
//
// Build Switch 1 (OLED/Erista):  make           (SWITCH2=0 default)
// Build Switch 2 (kaiHEN):       make SWITCH2=1  (needs ounce-devkit installed)
//
// USE_CORE 1: console ROM picker (sdmc:/roms) -> Genesis Plus GX.
//   In menu: Up/Down select, Left/Right jump 15, A load, + quit.  In game: d-pad/stick move, hold +/- to exit.
// USE_CORE 0: scrolling test pattern (platform smoke test, no core).
#include <switch.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <vector>
#include <string>
#include <algorithm>
#include <malloc.h>
#include <dirent.h>
#include <sys/stat.h>

#define USE_CORE 1        // 1 = emulator + ROM picker, 0 = test pattern
#if USE_CORE
#include "libretro.h"
#endif

// ---------------- EGL / GL ----------------
static EGLDisplay s_dpy; static EGLContext s_ctx; static EGLSurface s_sfc;
static GLuint s_prog, s_tex, s_vao, s_vbo;
static int g_vfmt = 2;   // libretro pixel format: 0 = 0RGB1555, 1 = XRGB8888, 2 = RGB565
static int g_cropx = 0, g_cropy = 0;   // pixels trimmed from each side (overscan)
static unsigned g_rot = 0;   // libretro rotation: 0..3 = 0/90/180/270 deg counter-clockwise

static const char* VS =
    "#version 300 es\n"
    "layout(location=0) in vec2 aPos; layout(location=1) in vec2 aUV;\n"
    "out vec2 vUV; void main(){ vUV=aUV; gl_Position=vec4(aPos,0.0,1.0); }";
static const char* FS =
    "#version 300 es\n"
    "precision mediump float; in vec2 vUV; out vec4 frag;\n"
    "uniform sampler2D uTex; void main(){ frag=texture(uTex,vUV); }";

static const float QUAD[] = { -1,-1, 0,1,  1,-1, 1,1,  -1,1, 0,0,  1,1, 1,0 };

static GLuint mkShader(GLenum t, const char* s){
    GLuint sh=glCreateShader(t); glShaderSource(sh,1,&s,nullptr); glCompileShader(sh);
    GLint ok; glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
    if(!ok){ char log[512]; glGetShaderInfoLog(sh,512,nullptr,log); printf("shader: %s\n",log); }
    return sh;
}

static bool initEgl(){
    s_dpy=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(!eglInitialize(s_dpy,nullptr,nullptr)) return false;
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint cfgA[]={ EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8, EGL_NONE };
    EGLConfig cfg; EGLint n;
    if(!eglChooseConfig(s_dpy,cfgA,&cfg,1,&n)||!n) return false;
    s_sfc=eglCreateWindowSurface(s_dpy,cfg,nwindowGetDefault(),nullptr);
    if(s_sfc==EGL_NO_SURFACE) return false;
    const EGLint ctxA[]={ EGL_CONTEXT_MAJOR_VERSION,3, EGL_NONE };
    s_ctx=eglCreateContext(s_dpy,cfg,EGL_NO_CONTEXT,ctxA);
    eglMakeCurrent(s_dpy,s_sfc,s_sfc,s_ctx);
    eglSwapInterval(s_dpy, 1);   // pace the loop to vsync so the core runs at real speed
    return true;
}

static void initGl(){
    GLuint vs=mkShader(GL_VERTEX_SHADER,VS), fs=mkShader(GL_FRAGMENT_SHADER,FS);
    s_prog=glCreateProgram(); glAttachShader(s_prog,vs); glAttachShader(s_prog,fs);
    glLinkProgram(s_prog); glUseProgram(s_prog);
    glGenVertexArrays(1,&s_vao); glBindVertexArray(s_vao);
    glGenBuffers(1,&s_vbo); glBindBuffer(GL_ARRAY_BUFFER,s_vbo);
    glBufferData(GL_ARRAY_BUFFER,sizeof(QUAD),QUAD,GL_STATIC_DRAW);
    glVertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,16,(void*)0);
    glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,16,(void*)8);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glGenTextures(1,&s_tex); glBindTexture(GL_TEXTURE_2D,s_tex);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
}

// Rebuild the fullscreen quad for a rotation, and pillarbox portrait games to 3:4.
static void setQuad(unsigned rot, bool portrait){
    static const float UV[4][8] = {   // texcoords per screen corner: BL, BR, TL, TR
        {0,1, 1,1, 0,0, 1,0},         // 0
        {0,0, 0,1, 1,0, 1,1},         // 90 CCW
        {1,0, 0,0, 1,1, 0,1},         // 180
        {1,1, 1,0, 0,1, 0,0},         // 270 CCW
    };
    const float sx = portrait ? (3.0f/4.0f)*(720.0f/1280.0f) : 1.0f;   // 3:4 on a 1280x720 screen
    const float* uv = UV[rot&3];
    float q[16] = { -sx,-1, uv[0],uv[1],   sx,-1, uv[2],uv[3],
                    -sx, 1, uv[4],uv[5],   sx, 1, uv[6],uv[7] };
    glBindBuffer(GL_ARRAY_BUFFER,s_vbo);
    glBufferSubData(GL_ARRAY_BUFFER,0,sizeof q,q);
}

static std::vector<uint16_t> s_conv;   // scratch when converting non-565 formats
static void renderFrame(const void* px, unsigned w, unsigned h, size_t pitch){
    if(px){
        unsigned cx = (2u*(unsigned)g_cropx < w) ? (unsigned)g_cropx : 0;
        unsigned cy = (2u*(unsigned)g_cropy < h) ? (unsigned)g_cropy : 0;
        unsigned cw = w - 2*cx, ch = h - 2*cy;
        // what the player sees: rotated 90/270 swaps width and height
        bool portrait = (g_rot&1) ? (cw > ch) : (ch > cw);
        static unsigned lastRot = ~0u; static bool lastPortrait = false;
        if(g_rot!=lastRot || portrait!=lastPortrait){
            setQuad(g_rot,portrait); lastRot=g_rot; lastPortrait=portrait;
        }
        glBindTexture(GL_TEXTURE_2D,s_tex);
        if(g_vfmt==2){                                   // RGB565: upload directly
            const uint8_t* base=(const uint8_t*)px + cy*pitch + cx*2;
            glPixelStorei(GL_UNPACK_ROW_LENGTH,(GLint)(pitch/2));
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,cw,ch,0,GL_RGB,GL_UNSIGNED_SHORT_5_6_5,base);
            glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        }else{                                           // convert to RGB565 first
            s_conv.resize((size_t)cw*ch);
            if(g_vfmt==1){                               // XRGB8888 (little-endian B,G,R,X)
                for(unsigned y=0;y<ch;++y){
                    const uint32_t* s=(const uint32_t*)((const uint8_t*)px+(y+cy)*pitch)+cx;
                    uint16_t* d=&s_conv[(size_t)y*cw];
                    for(unsigned x=0;x<cw;++x){ uint32_t p=s[x];
                        d[x]=(uint16_t)((((p>>16)&0xF8)<<8)|(((p>>8)&0xFC)<<3)|((p&0xF8)>>3)); }
                }
            }else{                                       // 0RGB1555
                for(unsigned y=0;y<ch;++y){
                    const uint16_t* s=(const uint16_t*)((const uint8_t*)px+(y+cy)*pitch)+cx;
                    uint16_t* d=&s_conv[(size_t)y*cw];
                    for(unsigned x=0;x<cw;++x){ uint16_t p=s[x];
                        d[x]=(uint16_t)(((p&0x7C00)<<1)|((p&0x03E0)<<1)|(p&0x001F)); }
                }
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGB,cw,ch,0,GL_RGB,GL_UNSIGNED_SHORT_5_6_5,s_conv.data());
        }
    }
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_STRIP,0,4);
    eglSwapBuffers(s_dpy,s_sfc);
}

// ---------------- libretro core glue ----------------
#if USE_CORE
// Per-core ROM folder + extensions, selected by the Makefile's CORE= (-DCORE_*).
#if defined(CORE_SNES9X)
  #define ROM_DIR "sdmc:/roms/snes"
  static const char* ROM_EXTS[] = { "sfc","smc","fig","swc", nullptr };
#elif defined(CORE_NES)
  #define ROM_DIR "sdmc:/roms/nes"
  static const char* ROM_EXTS[] = { "nes","unf","fds", nullptr };
  #define CROP_X 8            // hide the NES left/right overscan columns
  #define CROP_Y 0
#elif defined(CORE_GB)
  #define ROM_DIR "sdmc:/roms/gb"
  static const char* ROM_EXTS[] = { "gb","gbc","sgb", nullptr };
#elif defined(CORE_FBNEO)
  #define ROM_DIR "sdmc:/roms/arcade"
  static const char* ROM_EXTS[] = { "zip","7z", nullptr };
#else  /* CORE_GENESIS (default) */
  #define ROM_DIR "sdmc:/roms/genesis"
  static const char* ROM_EXTS[] = { "md","gen","bin","smd","sg", nullptr };
#endif
#ifndef CROP_X
  #define CROP_X 0
#endif
#ifndef CROP_Y
  #define CROP_Y 0
#endif

static bool hasRomExt(const char* name){
    const char* dot=strrchr(name,'.'); if(!dot) return false;
    char e[8]={0}; int j=0;
    for(const char* p=dot+1; *p && j<7; ++p) e[j++]=(char)tolower((unsigned char)*p);
    for(int i=0; ROM_EXTS[i]; ++i) if(!strcmp(e,ROM_EXTS[i])) return true;
    return false;
}

// Console-mode ROM browser. Returns true and fills `out` with a full path, or
// false if the user quit. Runs entirely before GL is brought up.
static bool pickRom(PadState* pad, char* out, size_t outsz){
    std::vector<std::string> roms;
    DIR* d=opendir(ROM_DIR);
    if(d){ struct dirent* e; while((e=readdir(d))) if(hasRomExt(e->d_name)) roms.push_back(e->d_name); closedir(d); }
    std::sort(roms.begin(),roms.end());

    consoleInit(NULL);
    const int ROWS=40;
    const int JUMP=15;   // Left/Right jump size
    // hold-to-repeat timing (time-based, so it doesn't depend on loop speed)
    const u64 MS=1000000ULL;
    const u64 DELAY=400*MS;          // hold this long before repeating
    const u64 RATE_STEP=60*MS;       // Up/Down repeat: ~16 games/sec
    const u64 RATE_JUMP=150*MS;      // Left/Right repeat: ~6 jumps/sec
    u64 nUp=0,nDown=0,nLeft=0,nRight=0;
    int sel=0; bool draw=true;
    while(appletMainLoop()){
        padUpdate(pad);
        u64 kd=padGetButtonsDown(pad);
        u64 kh=padGetButtons(pad);
        u64 now=armTicksToNs(armGetSystemTick());
        // 1 = first press, 2 = repeat while held, 0 = nothing
        auto repeat=[&](u64 btn, u64& next, u64 rate)->int{
            if(kd&btn){ next=now+DELAY; return 1; }
            if((kh&btn) && now>=next){ next=now+rate; return 2; }
            return 0;
        };

        if(roms.empty()){
            if(draw){ consoleClear(); printf("No ROMs found in %s\n\n+ : quit\n",ROM_DIR); consoleUpdate(NULL); draw=false; }
            if(kd&HidNpadButton_Plus){ consoleExit(NULL); return false; }
            svcSleepThread(10*MS);
            continue;
        }
        const int n=(int)roms.size();
        // Up/Down: a single press wraps around the list; holding stops at the ends
        if(int r=repeat(HidNpadButton_Down,nDown,RATE_STEP)){
            if(sel<n-1) sel++; else if(r==1) sel=0;
            draw=true;
        }
        if(int r=repeat(HidNpadButton_Up,nUp,RATE_STEP)){
            if(sel>0) sel--; else if(r==1) sel=n-1;
            draw=true;
        }
        // Left/Right: jump 15, press or hold; stops at the ends
        if(repeat(HidNpadButton_Right,nRight,RATE_JUMP)){ sel+=JUMP; if(sel>n-1) sel=n-1; draw=true; }
        if(repeat(HidNpadButton_Left, nLeft, RATE_JUMP)){ sel-=JUMP; if(sel<0) sel=0; draw=true; }
        if(kd&HidNpadButton_Plus){ consoleExit(NULL); return false; }
        if(kd&HidNpadButton_A){
            snprintf(out,outsz,"%s/%s",ROM_DIR,roms[sel].c_str());
            consoleExit(NULL); return true;
        }
        if(draw){
            int top=sel-ROWS/2; if(top<0) top=0;
            if(top>(int)roms.size()-ROWS) top=(int)roms.size()-ROWS; if(top<0) top=0;
            consoleClear();
            printf("Select a ROM        A: load   +: quit\n");
            printf("Up/Down: move 1   Left: back 15   Right: forward 15   (hold to scroll)\n");
            printf("%d game(s) in %s\n\n", (int)roms.size(), ROM_DIR);
            for(int i=top; i<(int)roms.size() && i<top+ROWS; ++i)
                printf("%s %s\n", i==sel?">":" ", roms[i].c_str());
            consoleUpdate(NULL);
            draw=false;
        }
        svcSleepThread(10*MS);   // poll at ~100Hz instead of spinning the CPU
    }
    consoleExit(NULL); return false;
}

// audout ring, resampled to the fixed 48kHz / stereo / s16 device.
#define AUD_BUFS   4
#define AUD_FRAMES 2048
static AudioOutBuffer s_ab[AUD_BUFS];
static AudioOutBuffer* s_free[AUD_BUFS];
static int    s_freeN=0;
static u32    s_devRate=48000;
static double s_srcRate=44100.0;
static double s_phase=0.0;
static std::vector<int16_t> s_src, s_out;

static void audInit(double srcRate){
    s_devRate=audoutGetSampleRate();
    s_srcRate=srcRate>0?srcRate:44100.0;
    size_t bytes=((size_t)AUD_FRAMES*2*sizeof(int16_t)+0xFFF)&~0xFFFULL;
    for(int i=0;i<AUD_BUFS;i++){
        s_ab[i].buffer=memalign(0x1000,bytes);
        s_ab[i].buffer_size=bytes; s_ab[i].data_size=0; s_ab[i].data_offset=0;
        s_free[s_freeN++]=&s_ab[i];
    }
}
static void audPump(){
    double step=s_srcRate/(double)s_devRate;
    size_t srcFrames=s_src.size()/2;
    while((size_t)s_phase+1<srcFrames){
        size_t i=(size_t)s_phase; double f=s_phase-(double)i;
        int16_t L0=s_src[2*i],R0=s_src[2*i+1],L1=s_src[2*i+2],R1=s_src[2*i+3];
        s_out.push_back((int16_t)(L0+(L1-L0)*f));
        s_out.push_back((int16_t)(R0+(R1-R0)*f));
        s_phase+=step;
    }
    size_t consumed=(size_t)s_phase;
    if(consumed){ s_src.erase(s_src.begin(),s_src.begin()+consumed*2); s_phase-=(double)consumed; }
    AudioOutBuffer* rel; u32 n;
    while(R_SUCCEEDED(audoutGetReleasedAudioOutBuffer(&rel,&n)) && n>0 && rel){
        if(s_freeN<AUD_BUFS) s_free[s_freeN++]=rel;
    }
    const size_t FR=AUD_FRAMES;
    while(s_freeN>0 && s_out.size()>=FR*2){
        AudioOutBuffer* b=s_free[--s_freeN];
        size_t bytes=FR*2*sizeof(int16_t);
        memcpy(b->buffer,s_out.data(),bytes);
        b->data_size=bytes;
        s_out.erase(s_out.begin(),s_out.begin()+FR*2);
        audoutAppendAudioOutBuffer(b);
    }
    const size_t CAP=(size_t)AUD_FRAMES*2*3;   // safety: cap latency at ~3 buffers
    if(s_out.size()>CAP) s_out.erase(s_out.begin(), s_out.end()-CAP);
}

static u64 g_held=0;
static void cb_video(const void* d, unsigned w, unsigned h, size_t p){ renderFrame(d,w,h,p); }
static size_t cb_audio(const int16_t* d, size_t fr){ s_src.insert(s_src.end(),d,d+fr*2); return fr; }
static void cb_poll(void){}
static int16_t cb_input(unsigned port, unsigned dev, unsigned, unsigned id){
    if(port||dev!=RETRO_DEVICE_JOYPAD) return 0;
    switch(id){
        case RETRO_DEVICE_ID_JOYPAD_A:     return !!(g_held&HidNpadButton_A);
        case RETRO_DEVICE_ID_JOYPAD_B:     return !!(g_held&HidNpadButton_B);
        case RETRO_DEVICE_ID_JOYPAD_X:     return !!(g_held&HidNpadButton_X);
        case RETRO_DEVICE_ID_JOYPAD_Y:     return !!(g_held&HidNpadButton_Y);
        case RETRO_DEVICE_ID_JOYPAD_START: return !!(g_held&HidNpadButton_Plus);
        case RETRO_DEVICE_ID_JOYPAD_SELECT:return !!(g_held&HidNpadButton_Minus);
        case RETRO_DEVICE_ID_JOYPAD_L:     return !!(g_held&HidNpadButton_L);
        case RETRO_DEVICE_ID_JOYPAD_R:     return !!(g_held&HidNpadButton_R);
        case RETRO_DEVICE_ID_JOYPAD_UP:    return !!(g_held&HidNpadButton_Up);
        case RETRO_DEVICE_ID_JOYPAD_DOWN:  return !!(g_held&HidNpadButton_Down);
        case RETRO_DEVICE_ID_JOYPAD_LEFT:  return !!(g_held&HidNpadButton_Left);
        case RETRO_DEVICE_ID_JOYPAD_RIGHT: return !!(g_held&HidNpadButton_Right);
    }
    return 0;
}
static bool cb_env(unsigned cmd, void* data){
    switch(cmd){
        case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: g_vfmt=*(const int*)data; return true;  // 0/1/2
        case RETRO_ENVIRONMENT_SET_ROTATION: g_rot = *(const unsigned*)data & 3; return true;
        case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char**)data="sdmc:/retro"; return true;
        case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool*)data=true; return true;
        default: return false;
    }
}

// in-game battery save (SRAM): persisted to sdmc:/retro/saves/<rom>.srm
static char   g_srampath[800];
static void*  g_sram=nullptr;
static size_t g_sramsz=0;
static void sramLoad(){ if(!g_sram||!g_sramsz) return;
    FILE* f=fopen(g_srampath,"rb"); if(f){ fread(g_sram,1,g_sramsz,f); fclose(f); } }
static void sramSave(){ if(!g_sram||!g_sramsz) return;
    FILE* f=fopen(g_srampath,"wb"); if(f){ fwrite(g_sram,1,g_sramsz,f); fclose(f); } }
#endif

int main(int, char**){
    padConfigureInput(1,HidNpadStyleSet_NpadStandard);
    PadState pad; padInitializeDefault(&pad);
    audoutInitialize(); audoutStartAudioOut();

#if USE_CORE
    char rompath[768];
    if(!pickRom(&pad, rompath, sizeof rompath)){   // console menu owns stdout here
        audoutStopAudioOut(); audoutExit();
        return 0;
    }
#endif

    // menu done -> now send stdout to the SD log for the GL/core phase
    freopen("sdmc:/genesis.log","w",stdout); setvbuf(stdout,NULL,_IOLBF,0);

    if(!initEgl()){ printf("initEgl failed\n"); audoutExit(); return 1; }
    initGl();
    glClearColor(0,0,0,1);
    printf("GL_VERSION: %s\n", glGetString(GL_VERSION));

#if USE_CORE
    retro_set_environment(cb_env); retro_set_video_refresh(cb_video);
    retro_set_audio_sample_batch(cb_audio); retro_set_input_poll(cb_poll);
    retro_set_input_state(cb_input);
    retro_init();
    // need_fullpath cores (e.g. FBNeo) open the file themselves and want the
    // path, not a buffer; others load from a RAM buffer.
    struct retro_system_info si{}; retro_get_system_info(&si);
    std::vector<uint8_t> rom;
    struct retro_game_info gi{}; gi.path=rompath;
    if(si.need_fullpath){
        gi.data=nullptr; gi.size=0;
    }else{
        FILE* f=fopen(rompath,"rb");
        if(f){ fseek(f,0,SEEK_END); long n=ftell(f); fseek(f,0,SEEK_SET);
               rom.resize(n); fread(rom.data(),1,n,f); fclose(f); }
        gi.data=rom.data(); gi.size=rom.size();
    }
    retro_load_game(&gi);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    struct retro_system_av_info av; retro_get_system_av_info(&av);
    audInit(av.timing.sample_rate);
    g_cropx = CROP_X; g_cropy = CROP_Y;   // per-core overscan crop

    // in-game save: map <rom>.srm, create folders, load any existing save
    g_sram   = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    g_sramsz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    mkdir("sdmc:/retro",0777); mkdir("sdmc:/retro/saves",0777);
    { // one save folder per system (named after the ROM folder) so same-named games can't collide
      const char* sys=strrchr(ROM_DIR,'/'); sys=sys?sys+1:"misc";
      char savedir[256]; snprintf(savedir,sizeof savedir,"sdmc:/retro/saves/%s",sys);
      mkdir(savedir,0777);
      const char* sl=strrchr(rompath,'/'); const char* bn=sl?sl+1:rompath;
      snprintf(g_srampath,sizeof g_srampath,"%s/%s",savedir,bn);
      char* dot=strrchr(g_srampath,'.'); if(dot) strcpy(dot,".srm"); else strcat(g_srampath,".srm"); }
    sramLoad();
#endif

    while(appletMainLoop()){
        padUpdate(&pad);
        u64 held=padGetButtons(&pad);
        HidAnalogStickState ls=padGetStickPos(&pad,0);   // left stick -> d-pad
        const int DZ=12000;
        if(ls.x<-DZ) held|=HidNpadButton_Left;
        if(ls.x> DZ) held|=HidNpadButton_Right;
        if(ls.y> DZ) held|=HidNpadButton_Up;             // libnx: +Y is up
        if(ls.y<-DZ) held|=HidNpadButton_Down;
        // exit = hold Plus+Minus for ~1 second (ZL+ZR stays free for Ultrahand)
        { static int exitHold=0;
          if((held&HidNpadButton_Plus) && (held&HidNpadButton_Minus)) { if(++exitHold>=60) break; }
          else exitHold=0; }
#if USE_CORE
        g_held=held; retro_run(); audPump();
        { static unsigned fr=0; if(g_sramsz && (++fr % 1800)==0) sramSave(); }  // autosave ~30s
#else
        static unsigned t=0; const unsigned W=320,H=240; static std::vector<uint16_t> tp(W*H);
        unsigned b=(held&HidNpadButton_A)?0x1F:0x08;
        for(unsigned y=0;y<H;++y) for(unsigned x=0;x<W;++x)
            tp[y*W+x]=((((x+t)>>3)&0x1F)<<11)|(((y>>2)&0x3F)<<5)|b;
        renderFrame(tp.data(),W,H,W*2); ++t;
#endif
    }

#if USE_CORE
    sramSave();                 // flush in-game save on exit
    retro_unload_game(); retro_deinit();
#endif
    eglMakeCurrent(s_dpy,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    eglDestroyContext(s_dpy,s_ctx); eglDestroySurface(s_dpy,s_sfc); eglTerminate(s_dpy);
    audoutStopAudioOut(); audoutExit();
    return 0;
}
