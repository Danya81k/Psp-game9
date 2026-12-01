/*
 *  ПИКСЕЛЬНАЯ СТРЕЛЯЛКА ДЛЯ PSP  (homebrew, PSPSDK / pspdev)
 *
 *  Управление в игре:
 *    D-pad / аналог  - ходить          X (крест)        - прыжок
 *    Квадрат / Круг  - стрелять        D-pad ВВЕРХ+огонь - стрелять вверх
 *    L / R           - сменить оружие  START            - пауза
 *  В меню: D-pad - выбор, X - ОК, Круг - назад.
 *
 *  Вся графика (пиксель-арт) и вся музыка рисуются/синтезируются кодом,
 *  внешних файлов не нужно. Прогресс хранится в save.dat рядом с EBOOT.PBP
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>

#ifdef __PSP__
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspaudio.h>
#include <pspge.h>
#include <psppower.h>
PSP_MODULE_INFO("PIXELSHOOTER", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
#else
#define PSP_CTRL_SELECT   0x000001
#define PSP_CTRL_START    0x000008
#define PSP_CTRL_UP       0x000010
#define PSP_CTRL_RIGHT    0x000020
#define PSP_CTRL_DOWN     0x000040
#define PSP_CTRL_LEFT     0x000080
#define PSP_CTRL_LTRIGGER 0x000100
#define PSP_CTRL_RTRIGGER 0x000200
#define PSP_CTRL_TRIANGLE 0x001000
#define PSP_CTRL_CIRCLE   0x002000
#define PSP_CTRL_CROSS    0x004000
#define PSP_CTRL_SQUARE   0x008000
#endif

/* ===================================================================== */
/*  Настройки                                                             */
/* ===================================================================== */
/* Название игры (показывается в меню сверху). Пока пусто - придумаем позже. */
#define GAME_TITLE "CHICKEN JACK"

#define SW 240          /* логическое разрешение (экран PSP 480x272, масштаб x2) */
#define SH 136
#define T 16            /* размер клетки */
#define GROUND_Y 112    /* y поверхности земли на высоте 0 */
#define GRAV 0.25f
#define PI_F 3.14159265f
#define MAXE 24
#define MAXB 48
#define MAXP 220
#define MAXEP 28
#define MAXPOP 16
#define MAXEX 8
#define NLEVELS 10
#define NWEAPONS 5
#define COIN_PER_KILL 5
#define PLAYER_MAXHP 5

#define RGB(r,g,b) (0xFF000000u|((uint32_t)(b)<<16)|((uint32_t)(g)<<8)|(uint32_t)(r))

/* ===================================================================== */
/*  Генератор случайных чисел                                             */
/* ===================================================================== */
static uint32_t rng_s = 2463534242u;
static uint32_t rnd32(void){ rng_s ^= rng_s<<13; rng_s ^= rng_s>>17; rng_s ^= rng_s<<5; return rng_s; }
static int rnd(int n){ return (int)(rnd32() % (uint32_t)n); }
static uint32_t hash2(int a,int b){
    uint32_t h=(uint32_t)a*374761393u + (uint32_t)b*668265263u;
    h=(h^(h>>13))*1274126177u; return h^(h>>16);
}

/* ===================================================================== */
/*  Звук: чиптюн-синтезатор (музыка + эффекты)                            */
/* ===================================================================== */
#define SRATE 44100
#define AUDIO_BUF 1024

enum { SFX_SHOT,SFX_SHOTGUN,SFX_SMG,SFX_LASER,SFX_ROCKET,SFX_HIT,SFX_KILL,SFX_COIN,
       SFX_HURT,SFX_JUMP,SFX_SELECT,SFX_BUY,SFX_DENY,SFX_EXPLODE,SFX_DIE,SFX_WIN,SFX_BOSS };

typedef struct { int noise; float f0,f1; int ms; float vol; } SfxDef;
static const SfxDef SFXD[] = {
    {0, 900, 300,  90,0.16f}, {1, 600, 200, 150,0.22f}, {0,1100, 500,  55,0.12f},
    {0,1800, 400, 160,0.14f}, {1, 300, 120, 260,0.22f}, {1, 900, 500,  60,0.13f},
    {0, 500, 120, 160,0.18f}, {0,1300,1900, 120,0.12f}, {1, 400, 100, 260,0.26f},
    {0, 300, 700, 120,0.10f}, {0, 800, 800,  50,0.10f}, {0, 600,1500, 260,0.16f},
    {0, 200, 150, 160,0.14f}, {1, 400,  60, 420,0.30f}, {0, 500,  60, 900,0.22f},
    {0, 400,1400, 800,0.16f}, {1, 200,  50, 600,0.26f}
};

typedef struct { float ph,f0,f1,vol,nv; int n,total,noise; } Voice;
#define NVOICE 8
static Voice voices[NVOICE];
static volatile int sq_w=0, sq_r=0;
static int sq[32];
static volatile int a_track_req = -1;

static void sfx(int id){ int n=(sq_w+1)&31; if(n==sq_r) return; sq[sq_w]=id; sq_w=n; }
static void music(int t){ a_track_req=t; }

typedef struct { int root; const int *scale; int bpm; int prog[4]; int contour; int mask; int drums; } Track;
static const int SC_MAJ[7]={0,2,4,5,7,9,11}, SC_MIN[7]={0,2,3,5,7,8,10}, SC_PHD[7]={0,1,4,5,7,8,10},
                 SC_DOR[7]={0,2,3,5,7,9,10}, SC_MNH[7]={0,2,3,5,7,8,11}, SC_MIX[7]={0,2,4,5,7,9,10},
                 SC_PHR[7]={0,1,3,5,7,8,10};
static const int CONT[3][16]={
    {0,2,4,2,5,4,2,0, 0,2,4,5,4,2,1,2},
    {0,4,2,4,5,4,2,4, 0,2,4,5,6,5,4,2},
    {4,2,0,2,4,5,4,2, 2,4,5,6,5,4,2,0}
};
static const Track TR[12]={
 /*0 меню   */ {48,SC_MAJ, 96,{0,5,3,4},0,0xFFFF,0},
 /*1 поляна */ {48,SC_MAJ,116,{0,3,4,0},1,0xFFFF,1},
 /*2 лес    */ {45,SC_MIN,106,{0,5,3,4},0,0xF7F7,1},
 /*3 пустыня*/ {50,SC_PHD,122,{0,1,0,6},2,0xFFFF,1},
 /*4 снега  */ {52,SC_DOR, 94,{0,3,5,4},1,0xDDDD,1},
 /*5 болото */ {54,SC_MNH,100,{0,5,3,4},2,0xF7F7,1},
 /*6 горы   */ {55,SC_MIX,118,{0,6,3,4},0,0xFFFF,1},
 /*7 вулкан */ {47,SC_PHR,134,{0,1,0,6},2,0xFFFF,1},
 /*8 кладб. */ {49,SC_MIN, 88,{0,5,2,6},1,0xDDDD,1},
 /*9 ледник */ {56,SC_DOR,100,{0,4,3,4},0,0xFFFF,1},
 /*10 замок */ {50,SC_MNH,142,{0,5,6,4},2,0xFFFF,1},
 /*11 босс  */ {45,SC_PHR,158,{0,1,0,1},2,0xFFFF,1}
};

static float mtof(int m){ return 440.0f*powf(2.0f,(float)(m-69)/12.0f); }

static int   s_track=-1, s_step=0, s_left=0;
static float lead_f=440,lead_ph=0,lead_env=0, bass_f=110,bass_ph=0,bass_env=0;
static float arp_f=660.0f,arp_ph=0.0f,arp_env=0.0f;
static float pad_f=220.0f,pad_ph=0.0f,pad_env=0.0f;
static float pad2_f=330.0f,pad2_ph=0.0f,pad2_env=0.0f;
static float kick_env=0,kick_ph=0,sn_env=0,hat_env=0;
static uint32_t nz=1;

static void voice_start(int id){
    if(id<0||id>=(int)(sizeof(SFXD)/sizeof(SFXD[0]))) return;
    int best=0;
    for(int i=0;i<NVOICE;i++){ if(voices[i].n<=0){best=i;break;} if(voices[i].n<voices[best].n) best=i; }
    Voice *v=&voices[best]; const SfxDef *d=&SFXD[id];
    v->ph=0; v->f0=d->f0; v->f1=d->f1; v->vol=d->vol; v->noise=d->noise; v->nv=0;
    v->total=v->n=(int)(SRATE*d->ms/1000);
}

static void seq_step(const Track *t){
    int bar=(s_step>>3)&3, st=s_step&15, chord=t->prog[bar];
    if((t->mask>>st)&1){
        int deg=chord+CONT[t->contour][st];
        int midi=t->root+12+t->scale[deg%7]+12*(deg/7);
        lead_f=mtof(midi); lead_env=1.0f;
    }
    if((s_step&3)==0){ bass_f=mtof(t->root+t->scale[chord%7]+12*(chord/7)); bass_env=1.0f; }
    /* Тихая аккордовая подложка делает темы шире, но остаётся лёгкой для PSP. */
    if((s_step&7)==0){
        int paddeg=chord+2;
        pad_f=mtof(t->root+12+t->scale[paddeg%7]+12*(paddeg/7));
        pad2_f=mtof(t->root+12+t->scale[(chord+4)%7]+12*((chord+4)/7));
        pad_env=0.30f; pad2_env=0.22f;
    }
    if((s_step&3)==2){ int d=chord+4; bass_f=mtof(t->root+t->scale[d%7]+12*(d/7)); bass_env=0.8f; }
    /* Короткие арпеджио добавляют мелодии объём, не требуя аудиофайлов. */
    { int arpdeg=chord+((s_step&3)==0?0:((s_step&3)==1?2:((s_step&3)==2?4:2)));
      arp_f=mtof(t->root+12+t->scale[arpdeg%7]+12*(arpdeg/7)); arp_env=0.42f; }
    if(t->drums){
        if((s_step&3)==0) kick_env=1.0f;
        if((s_step&7)==4) sn_env=1.0f;
        if(s_step&1) hat_env=1.0f;
    }
    s_step=(s_step+1)&31;
}

static void synth(int16_t *out,int n){
    int req=a_track_req;
    if(req!=s_track){ s_track=req; s_step=0; s_left=0; lead_env=bass_env=arp_env=pad_env=pad2_env=kick_env=sn_env=hat_env=0; }
    while(sq_r!=sq_w){ voice_start(sq[sq_r]); sq_r=(sq_r+1)&31; }
    const Track *t=(s_track>=0&&s_track<12)?&TR[s_track]:NULL;
    int step_len=t?(int)(SRATE*30.0f/(float)t->bpm):0;
    float duty=(s_track&1)?0.25f:0.33f;
    for(int i=0;i<n;i++){
        float s=0;
        if(t){
            if(s_left<=0){ seq_step(t); s_left+=step_len; }
            s_left--;
            lead_ph+=lead_f/SRATE; if(lead_ph>=1.0f) lead_ph-=1.0f;
            /* Основной мягкий pulse + треугольный обертон для более богатого чиптюна. */
            /* Более мягкий ведущий голос: треугольная волна впереди, pulse тише. */
            s+=(4.0f*fabsf(lead_ph-0.5f)-1.0f)*0.060f*lead_env;
            s+=(lead_ph<duty?1.0f:-1.0f)*0.025f*lead_env;
            lead_env*=0.99988f;
            bass_ph+=bass_f/SRATE; if(bass_ph>=1.0f) bass_ph-=1.0f;
            s+=(4.0f*fabsf(bass_ph-0.5f)-1.0f)*0.17f*bass_env;
            /* Тихая октава добавляет глубину, не перегружая динамик PSP. */
            s+=(bass_ph<0.5f?1.0f:-1.0f)*0.025f*bass_env;
            bass_env*=0.99995f;
            arp_ph+=arp_f/SRATE; if(arp_ph>=1.0f) arp_ph-=1.0f;
            s+=(arp_ph<0.22f?1.0f:-1.0f)*0.045f*arp_env;
            arp_env*=0.99955f;
            pad_ph+=pad_f/SRATE; if(pad_ph>=1.0f) pad_ph-=1.0f;
            s+=(1.0f-4.0f*fabsf(pad_ph-0.5f))*0.040f*pad_env;
            pad_env*=0.99996f;
            pad2_ph+=pad2_f/SRATE; if(pad2_ph>=1.0f) pad2_ph-=1.0f;
            s+=(1.0f-4.0f*fabsf(pad2_ph-0.5f))*0.026f*pad2_env;
            pad2_env*=0.99996f;
            nz=nz*1664525u+1013904223u;
            float nzf=((nz>>16)&0xFFFF)/32768.0f-1.0f;
            if(kick_env>0.001f){ kick_ph+=(45.0f+120.0f*kick_env)/SRATE; if(kick_ph>=1) kick_ph-=1; s+=sinf(kick_ph*2*PI_F)*0.30f*kick_env; kick_env*=0.9991f; }
            if(sn_env>0.001f){ s+=nzf*0.09f*sn_env; sn_env*=0.9994f; }
            if(hat_env>0.001f){ s+=nzf*0.035f*hat_env; hat_env*=0.9975f; }
        }
        for(int k=0;k<NVOICE;k++){
            Voice *v=&voices[k]; if(v->n<=0) continue;
            float u=1.0f-(float)v->n/(float)v->total;
            float f=v->f0+(v->f1-v->f0)*u, env=(1.0f-u);
            v->ph+=f/SRATE;
            if(v->noise){ if(v->ph>=1.0f){ v->ph-=1.0f; nz=nz*1664525u+1013904223u; v->nv=((nz>>16)&0xFFFF)/32768.0f-1.0f; } s+=v->nv*v->vol*env; }
            else { if(v->ph>=1.0f) v->ph-=1.0f; s+=(v->ph<0.5f?1.0f:-1.0f)*v->vol*env; }
            v->n--;
        }
        if(s>1.0f)s=1.0f; if(s<-1.0f)s=-1.0f;
        int16_t o=(int16_t)(s*29000.0f);
        out[i*2]=o; out[i*2+1]=o;
    }
}

#ifdef __PSP__
static int audio_thread(SceSize args,void *argp){
    static int16_t buf[AUDIO_BUF*2] __attribute__((aligned(64)));
    int ch=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,AUDIO_BUF,PSP_AUDIO_FORMAT_STEREO);
    if(ch<0) return 0;
    for(;;){ synth(buf,AUDIO_BUF); sceAudioOutputBlocking(ch,PSP_AUDIO_VOLUME_MAX,buf); }
    return 0;
}
#endif

/* ===================================================================== */
/*  Графика: примитивы                                                    */
/* ===================================================================== */
static uint32_t fb[SW*SH];
static uint32_t PAL[128];

static inline void px(int x,int y,uint32_t c){ if((unsigned)x<SW&&(unsigned)y<SH) fb[y*SW+x]=c; }
static void rect(int x,int y,int w,int h,uint32_t c){
    int x1=x+w,y1=y+h;
    if(w<=0||h<=0) return;
    if(x<0) x=0; if(y<0) y=0;
    if(x1>SW) x1=SW; if(y1>SH) y1=SH;
    if(x1<=x||y1<=y||x>=SW||y>=SH) return;
    for(int j=y;j<y1;j++){
        uint32_t *p=&fb[j*SW+x];
        for(int i=x;i<x1;i++) *p++=c;
    }
}
static uint32_t mix(uint32_t a,uint32_t b,int t){ /* t: 0..256 */
    uint32_t r=((a&255)*(256-t)+(b&255)*t)>>8;
    uint32_t g=(((a>>8)&255)*(256-t)+((b>>8)&255)*t)>>8;
    uint32_t bl=(((a>>16)&255)*(256-t)+((b>>16)&255)*t)>>8;
    return 0xFF000000u|(bl<<16)|(g<<8)|r;
}
static void circle(int cx,int cy,int r,uint32_t c){
    for(int dy=-r;dy<=r;dy++){
        int w=(int)sqrtf((float)(r*r-dy*dy)+0.5f);
        rect(cx-w,cy+dy,w*2+1,1,c);
    }
}
/* равнобедренный треугольник вершиной вверх; левая половина cl, правая cr */
static void tri2(int cx,int top,int h,int hw,uint32_t cl,uint32_t cr){
    for(int i=0;i<h;i++){
        int w=((i+1)*hw)/h;
        rect(cx-w,top+i,w+1,1,cl);
        if(w>0) rect(cx+1,top+i,w,1,cr);
    }
}
static void darken(void){ for(int i=0;i<SW*SH;i++) fb[i]=((fb[i]>>1)&0x007F7F7Fu)|0xFF000000u; }

#define F_H 1
#define F_V 2
#define F_FLASH 4
#define F_GHOST 8
static void spr(const char *const *rows,int h,int x,int y,int fl,uint32_t ca,uint32_t cq,int sc){
    int w=(int)strlen(rows[0]);
    for(int j=0;j<h;j++){
        const char *row=rows[(fl&F_V)?h-1-j:j];
        for(int i=0;i<w;i++){
            char ch=row[(fl&F_H)?w-1-i:i];
            if(ch=='.') continue;
            uint32_t c=PAL[(unsigned char)ch&127];
            if(ch=='a'&&ca) c=ca; else if(ch=='q'&&cq) c=cq;
            if(fl&F_FLASH) c=RGB(255,255,255);
            int X=x+i*sc,Y=y+j*sc;
            if((fl&F_GHOST)&&sc==1){ if((unsigned)X<SW&&(unsigned)Y<SH) fb[Y*SW+X]=mix(fb[Y*SW+X],c,175); }
            else rect(X,Y,sc,sc,c);
        }
    }
}
#define SPR(arr,x,y,fl,ca,cq,sc) spr(arr,(int)(sizeof(arr)/sizeof((arr)[0])),x,y,fl,ca,cq,sc)

/* ===================================================================== */
/*  Шрифт 5x7 (кириллица + цифры)                                         */
/* ===================================================================== */
static const uint8_t F_CYR[32][7]={
{0b01110,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001}, /* А */
{0b11111,0b10000,0b11110,0b10001,0b10001,0b10001,0b11110}, /* Б */
{0b11110,0b10001,0b10001,0b11110,0b10001,0b10001,0b11110}, /* В */
{0b11111,0b10000,0b10000,0b10000,0b10000,0b10000,0b10000}, /* Г */
{0b00111,0b01001,0b01001,0b01001,0b01001,0b11111,0b10001}, /* Д */
{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b11111}, /* Е */
{0b10101,0b10101,0b10101,0b01110,0b10101,0b10101,0b10101}, /* Ж */
{0b01110,0b10001,0b00001,0b00110,0b00001,0b10001,0b01110}, /* З */
{0b10001,0b10001,0b10011,0b10101,0b11001,0b10001,0b10001}, /* И */
{0b01010,0b10001,0b10011,0b10101,0b11001,0b10001,0b10001}, /* Й */
{0b10001,0b10010,0b10100,0b11000,0b10100,0b10010,0b10001}, /* К */
{0b00111,0b01001,0b01001,0b01001,0b01001,0b01001,0b10001}, /* Л */
{0b10001,0b11011,0b10101,0b10101,0b10001,0b10001,0b10001}, /* М */
{0b10001,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001}, /* Н */
{0b01110,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110}, /* О */
{0b11111,0b10001,0b10001,0b10001,0b10001,0b10001,0b10001}, /* П */
{0b11110,0b10001,0b10001,0b11110,0b10000,0b10000,0b10000}, /* Р */
{0b01110,0b10001,0b10000,0b10000,0b10000,0b10001,0b01110}, /* С */
{0b11111,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100}, /* Т */
{0b10001,0b10001,0b10001,0b01111,0b00001,0b10001,0b01110}, /* У */
{0b00100,0b01110,0b10101,0b10101,0b10101,0b01110,0b00100}, /* Ф */
{0b10001,0b10001,0b01010,0b00100,0b01010,0b10001,0b10001}, /* Х */
{0b10010,0b10010,0b10010,0b10010,0b10010,0b11111,0b00001}, /* Ц */
{0b10001,0b10001,0b10001,0b01111,0b00001,0b00001,0b00001}, /* Ч */
{0b10101,0b10101,0b10101,0b10101,0b10101,0b10101,0b11111}, /* Ш */
{0b10101,0b10101,0b10101,0b10101,0b10101,0b11111,0b00001}, /* Щ */
{0b11000,0b01000,0b01000,0b01110,0b01001,0b01001,0b01110}, /* Ъ */
{0b10001,0b10001,0b10001,0b11001,0b10101,0b10101,0b11001}, /* Ы */
{0b10000,0b10000,0b10000,0b11110,0b10001,0b10001,0b11110}, /* Ь */
{0b01110,0b10001,0b00001,0b00111,0b00001,0b10001,0b01110}, /* Э */
{0b10010,0b10101,0b10101,0b11101,0b10101,0b10101,0b10010}, /* Ю */
{0b01111,0b10001,0b10001,0b01111,0b00101,0b01001,0b10001}  /* Я */
};
static const uint8_t F_DIG[10][7]={
{0b01110,0b10001,0b10011,0b10101,0b11001,0b10001,0b01110},
{0b00100,0b01100,0b00100,0b00100,0b00100,0b00100,0b01110},
{0b01110,0b10001,0b00001,0b00010,0b00100,0b01000,0b11111},
{0b11110,0b00001,0b00001,0b01110,0b00001,0b00001,0b11110},
{0b00010,0b00110,0b01010,0b10010,0b11111,0b00010,0b00010},
{0b11111,0b10000,0b11110,0b00001,0b00001,0b10001,0b01110},
{0b00110,0b01000,0b10000,0b11110,0b10001,0b10001,0b01110},
{0b11111,0b00001,0b00010,0b00100,0b01000,0b01000,0b01000},
{0b01110,0b10001,0b10001,0b01110,0b10001,0b10001,0b01110},
{0b01110,0b10001,0b10001,0b01111,0b00001,0b00010,0b01100}
};
static const uint8_t F_LAT[26][7]={
{0b01110,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001}, /* A */
{0b11110,0b10001,0b10001,0b11110,0b10001,0b10001,0b11110}, /* B */
{0b01111,0b10000,0b10000,0b10000,0b10000,0b10000,0b01111}, /* C */
{0b11110,0b10001,0b10001,0b10001,0b10001,0b10001,0b11110}, /* D */
{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b11111}, /* E */
{0b11111,0b10000,0b10000,0b11110,0b10000,0b10000,0b10000}, /* F */
{0b01111,0b10000,0b10000,0b10111,0b10001,0b10001,0b01111}, /* G */
{0b10001,0b10001,0b10001,0b11111,0b10001,0b10001,0b10001}, /* H */
{0b01110,0b00100,0b00100,0b00100,0b00100,0b00100,0b01110}, /* I */
{0b00111,0b00010,0b00010,0b00010,0b10010,0b10010,0b01100}, /* J */
{0b10001,0b10010,0b10100,0b11000,0b10100,0b10010,0b10001}, /* K */
{0b10000,0b10000,0b10000,0b10000,0b10000,0b10000,0b11111}, /* L */
{0b10001,0b11011,0b10101,0b10101,0b10001,0b10001,0b10001}, /* M */
{0b10001,0b11001,0b10101,0b10011,0b10001,0b10001,0b10001}, /* N */
{0b01110,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110}, /* O */
{0b11110,0b10001,0b10001,0b11110,0b10000,0b10000,0b10000}, /* P */
{0b01110,0b10001,0b10001,0b10001,0b10101,0b10010,0b01101}, /* Q */
{0b11110,0b10001,0b10001,0b11110,0b10100,0b10010,0b10001}, /* R */
{0b01111,0b10000,0b10000,0b01110,0b00001,0b00001,0b11110}, /* S */
{0b11111,0b00100,0b00100,0b00100,0b00100,0b00100,0b00100}, /* T */
{0b10001,0b10001,0b10001,0b10001,0b10001,0b10001,0b01110}, /* U */
{0b10001,0b10001,0b10001,0b10001,0b10001,0b01010,0b00100}, /* V */
{0b10001,0b10001,0b10001,0b10101,0b10101,0b10101,0b01010}, /* W */
{0b10001,0b10001,0b01010,0b00100,0b01010,0b10001,0b10001}, /* X */
{0b10001,0b10001,0b01010,0b00100,0b00100,0b00100,0b00100}, /* Y */
{0b11111,0b00001,0b00010,0b00100,0b01000,0b10000,0b11111}  /* Z */
};
static const uint8_t F_COLON[7]={0,0b00100,0,0,0,0b00100,0};
static const uint8_t F_SLASH[7]={0b00001,0b00010,0b00010,0b00100,0b01000,0b01000,0b10000};
static const uint8_t F_PLUS[7]={0,0b00100,0b00100,0b11111,0b00100,0b00100,0};
static const uint8_t F_MINUS[7]={0,0,0,0b11111,0,0,0};
static const uint8_t F_DOT[7]={0,0,0,0,0,0b01100,0b01100};
static const uint8_t F_EXCL[7]={0b00100,0b00100,0b00100,0b00100,0b00100,0,0b00100};
static const uint8_t F_LT[7]={0b00010,0b00100,0b01000,0b10000,0b01000,0b00100,0b00010};
static const uint8_t F_GT[7]={0b01000,0b00100,0b00010,0b00001,0b00010,0b00100,0b01000};
static const uint8_t F_BLANK[7]={0,0,0,0,0,0,0};

static uint32_t next_cp(const char **s){
    unsigned char c=(unsigned char)**s;
    if(c<0x80){ (*s)++; return c; }
    if((c&0xE0)==0xC0){ uint32_t cp=((uint32_t)(c&0x1F)<<6)|((unsigned char)(*s)[1]&0x3F); *s+=2; return cp; }
    if((c&0xF0)==0xE0){ *s+=3; return ' '; }
    *s+=1; return ' ';
}
static const uint8_t *glyph(uint32_t cp){
    if(cp>='0'&&cp<='9') return F_DIG[cp-'0'];
    if(cp>='a'&&cp<='z') cp-=32;
    if(cp>='A'&&cp<='Z') return F_LAT[cp-'A'];
    if(cp=='_') return F_MINUS;
    if(cp==0x401) cp=0x415; /* Ё -> Е */
    if(cp>=0x430&&cp<=0x44F) cp-=0x20;
    if(cp>=0x410&&cp<=0x42F) return F_CYR[cp-0x410];
    switch(cp){
        case ':': return F_COLON; case '/': return F_SLASH; case '+': return F_PLUS; case '-': return F_MINUS;
        case '.': return F_DOT; case '!': return F_EXCL; case '<': return F_LT; case '>': return F_GT;
        default: return F_BLANK;
    }
}
static int text_w(const char *s,int sc){
    int n=0; while(*s){ next_cp(&s); n++; } return n? n*6*sc-sc : 0;
}
static void text_raw(const char *s,int x,int y,int sc,uint32_t col){
    while(*s){
        const uint8_t *g=glyph(next_cp(&s));
        for(int j=0;j<7;j++) for(int i=0;i<5;i++) if(g[j]&(1<<(4-i))) rect(x+i*sc,y+j*sc,sc,sc,col);
        x+=6*sc;
    }
}
static void text(const char *s,int x,int y,int sc,uint32_t col){
    text_raw(s,x+sc,y+sc,sc,RGB(16,16,32)); text_raw(s,x,y,sc,col);
}
static void text_c(const char *s,int cx,int y,int sc,uint32_t col){ text(s,cx-text_w(s,sc)/2,y,sc,col); }

/* ===================================================================== */
/*  Спрайты                                                               */
/* ===================================================================== */
#define HERO_TOP \
 "....kkkkkkkk....", "....kKkkkkkk....", "....kKkkkkkk....", "....kkkkkkkk....", "....kkkkkkkk....", \
 "...rrrrrrrrR....", "..kKKKKKKKkkkk..", "...cccccccccc...", "..cccccccccccc..", ".cccccccccccccc.", \
 ".cccccccccceecc.", ".cccccccccceecc.", ".cccccccccccccc.", ".cccccccccccccCC", ".cccccccccccccCC", \
 ".cccCCcccCCCccc.", ".ggCCgggCCCgggg.", "..dgggggggggggd.", "...dddddddddd..."
static const char *HERO_A[]={ HERO_TOP, "....bb....bb....", "....bb....bb....", "...Bbbb..Bbbb..." };
static const char *HERO_B[]={ HERO_TOP, "...bb......bb...", "...bb......bb...", "..Bbbb....Bbbb.." };

static const char *S_SLIME[]={
"............","....GGGG....","..GGGGGGGG..",".GwwGGGGwwG.",".GweGGGGweG.",
"GGGGGGGGGGGG","GHGGGGGGGGHG","GHHHHHHHHHHG",".HHHHHHHHHH."};
static const char *S_GOBLIN[]={
"............","G..........G","GG.GGGGGG.GG",".GGGGGGGGGG.","..GYeGGYeG..","...GGGGGG...",
"...GeeeeG...","..NNNNNNNN..",".GNNNNNNNNG.",".GNNMMMMNNG.","...NN..NN...","..MMM..MMM.."};
static const char *S_SKEL[]={
"............","...ZZZZZZ...","..ZZZZZZZZ..","..ZeeZZeeZ..","..ZeeZZeeZ..","...ZZZZZZ...",
"...ZZeZeZZ..","....ZZZZ....","..ZZZZZZZZ..",".Z.ZzZZzZ.Z.",".Z.ZZzzZZ.Z.",".Z..ZZZZ..Z.","...ZZ..ZZ...","..ZZZ..ZZZ.."};
static const char *S_MUSH[]={
"............","...FFFFFF...","..FFwwFFFF..",".FFFwwFFwwF.",".FFFFFFFFFF.","FFFFFFFFFFFF",
"RRRRRRRRRRRR","...CCCCCC...","...CeCCeCC..","...CCCCCC...","...CCCCCC...","..CCCCCCCC.."};
static const char *S_GHOST[]={
"............","...LLLLLL...","..LLLLLLLL..",".LLLLLLLLLL.",".LLeeLLeeLL.",".LLeeLLeeLL.",
".LLLLLLLLLL.",".LLLLeeLLLL.",".LLLLeeLLLL.",".LLLLLLLLLL.",".LLLLLLLLLL.","LLLLLLLLLLLL","LL.LLLL.LLLL","L..LL..LL..L"};
static const char *S_IMP[]={
".Y........Y.",".YF......FY.","..FFFFFFFF..","..FYeFFYeF..","..FFFFFFFF..","...FeeeeF...",
"..OOFFFFOO..",".OOOFFFFOOO.","..O.FFFF.O..","....FFFF....","...FF..FF...","..OOO..OOO.."};
static const char *S_GOLEM[]={
"................","....SSSSSSSS....","...SSSSSSSSSS...","...SSxxSSxxSS...","...SSSSSSSSSS...","....TTTTTTTT....",
".SSSSSSSSSSSSSS.","SSSSTSSSSSSTSSSS","SSSSSSSSSSSSSSSS","SSS.SSTSSTSS.SSS","SSS.SSSSSSSS.SSS","TTT.SSSSSSSS.TTT",
"....SSSSSSSS....","....SSS..SSS....","....SSS..SSS....","...TTTT..TTTT..."};

static const char *BOSS_HALF[24]={
"............","......Y....Y","......YY..YY","......YYYYYY",".....YYYYYYY","....aaaaaaaa",
"...aaaaaaaaa","...aaxxxaaaa","...aaaxxaaaa","...aaaaaaaaa","....aeeeeeee","....aaZaZaZa",
"...qqqaaaaaa","..qqqqqaaaaa",".qqqqqaaaaaa","qqqqqqaaaaaa","qqqqqqaaaaYY","qq.qqqaaaaaa",
"qq..qaaaaaaa","qq...aaaaaaa","....aaaaaaaa","....aaaaaaaa","....qqqqq...","...qqqqqq..."};
static char BOSS_FULL[24][25];
static const char *BOSS_ROWS[24];

static const char *S_HEART[]={".aa.aa.","awaaaaa","aaaaaaa",".aaaaa.","..aaa..","...a..."};
static const char *S_COIN[]={".YYY.","YYwYY","YwYOY","YYOOY",".YYY."};
static const char *S_LOCK[]={"..SSSS..",".S....S.",".S....S.","YYYYYYYY","YYYeeYYY","YYYeeYYY","YYYYYYYY","YYYYYYYY"};

static const char *G_PISTOL[]={"TTTTT.","TTTTTT","..TT..","..TT.."};
static const char *G_SHOTGUN[]={"TTTTTTTTTT","NNNNTTTTTT","NN..N....."};
static const char *G_SMG[]={"..TTTTTTT","TTTTTTTTT","..TT.TT..","..TT.....","..TT....."};
static const char *G_LASER[]={".TTTTTTLLL","TTTTTTTwLL","..TT......","..TT......"};
static const char *G_ROCKET[]={".HHHHHHHHHH.","GGGGGGGGGGGG","GGGGGGGGGGGG",".HHHHHHHHHH.","..TT........"};

static void init_sprites(void){
    memset(PAL,0,sizeof PAL);
    PAL['k']=RGB(26,31,30);   PAL['K']=RGB(52,60,58);   PAL['r']=RGB(176,58,44);  PAL['R']=RGB(124,37,25);
    PAL['c']=RGB(244,237,185);PAL['C']=RGB(207,203,156);PAL['g']=RGB(141,144,120);PAL['d']=RGB(74,76,66);
    PAL['b']=RGB(90,74,70);   PAL['B']=RGB(43,34,32);   PAL['e']=RGB(16,16,20);  PAL['w']=RGB(255,255,255);
    PAL['G']=RGB(75,191,75);  PAL['H']=RGB(44,122,52);  PAL['Y']=RGB(255,210,63);PAL['O']=RGB(240,138,36);
    PAL['P']=RGB(138,79,207); PAL['U']=RGB(74,42,122);  PAL['L']=RGB(176,228,255);PAL['N']=RGB(138,90,51);
    PAL['M']=RGB(90,56,32);   PAL['S']=RGB(154,160,166);PAL['T']=RGB(91,97,104); PAL['F']=RGB(255,74,28);
    PAL['Z']=RGB(232,228,212);PAL['z']=RGB(176,170,150);PAL['x']=RGB(255,32,32); PAL['a']=RGB(160,160,160);
    PAL['q']=RGB(100,100,100);
    for(int j=0;j<24;j++){
        for(int i=0;i<12;i++){ BOSS_FULL[j][i]=BOSS_HALF[j][i]; BOSS_FULL[j][23-i]=BOSS_HALF[j][i]; }
        BOSS_FULL[j][24]=0; BOSS_ROWS[j]=BOSS_FULL[j];
    }
}

/* ===================================================================== */
/*  Оружие                                                                */
/* ===================================================================== */
typedef struct {
    const char *name; int price,dmg,rate,pellets; float spread,speed; int life,pierce,rocket; uint32_t col;
    const char *const *spr; int sh; int tempo; int sfxid;
} Weapon;
#define WSPR(a) a,(int)(sizeof(a)/sizeof((a)[0]))
static const Weapon WP[NWEAPONS]={
 {"ПИСТОЛЕТ",  0,1,18,1,0.00f,4.2f,55,0,0,RGB(255,235,140),WSPR(G_PISTOL), 2,SFX_SHOT},
 {"ДРОБОВИК",100,1,40,5,0.30f,3.8f,26,0,0,RGB(255,200, 80),WSPR(G_SHOTGUN),1,SFX_SHOTGUN},
 {"АВТОМАТ", 250,1, 7,1,0.07f,5.0f,50,0,0,RGB(255,245,170),WSPR(G_SMG),    5,SFX_SMG},
 {"ЛАЗЕР",   500,2,15,1,0.00f,7.5f,48,1,0,RGB(120,240,255),WSPR(G_LASER),  3,SFX_LASER},
 {"РАКЕТНИЦА",900,5,48,1,0.00f,2.8f,90,0,1,RGB(255,120, 40),WSPR(G_ROCKET),1,SFX_ROCKET}
};
static int gun_w(int w){ return (int)strlen(WP[w].spr[0]); }

/* ===================================================================== */
/*  Темы локаций                                                          */
/* ===================================================================== */
enum { TR_ROUND,TR_PINE,TR_SNOWPINE,TR_CACTUS,TR_DEAD,TR_CRYSTAL,TR_LAVA };
enum { AMB_NONE,AMB_SNOW,AMB_ASH };
typedef struct {
    const char *name; uint32_t sky0,sky1,cloud,far,gtop,gbody,gdark,rock,rockd;
    int tree; uint32_t tA,tB; int amb; int night;
} Theme;
static const Theme TH[NLEVELS+1]={
 /*0 меню  */{"ПОЛЯНА",   RGB(92,170,240),RGB(176,224,252),RGB(255,255,255),RGB(124,176,206),RGB(86,190,68),RGB(124,84,48),RGB(96,62,36),RGB(138,138,146),RGB(104,104,114),TR_ROUND,RGB(46,150,60),RGB(110,70,40),AMB_NONE,0},
 /*1 поляна*/{"ПОЛЯНА",   RGB(92,170,240),RGB(176,224,252),RGB(255,255,255),RGB(124,176,206),RGB(86,190,68),RGB(124,84,48),RGB(96,62,36),RGB(138,138,146),RGB(104,104,114),TR_ROUND,RGB(46,150,60),RGB(110,70,40),AMB_NONE,0},
 /*2 лес   */{"ЛЕС",      RGB(60,116,150),RGB(160,208,176),RGB(210,236,226),RGB(62,112,100),RGB(52,150,60),RGB(96,66,40),RGB(70,48,30),RGB(110,120,100),RGB(80,90,74),TR_PINE,RGB(28,112,62),RGB(100,66,40),AMB_NONE,0},
 /*3 пуст. */{"ПУСТЫНЯ",  RGB(240,170,90),RGB(255,232,166),RGB(255,244,214),RGB(222,164,104),RGB(240,208,120),RGB(214,170,90),RGB(190,142,70),RGB(200,126,82),RGB(160,92,60),TR_CACTUS,RGB(60,156,72),RGB(40,110,50),AMB_NONE,0},
 /*4 снега */{"СНЕГА",    RGB(120,150,204),RGB(224,238,252),RGB(255,255,255),RGB(184,204,234),RGB(245,250,255),RGB(170,190,215),RGB(140,160,190),RGB(150,170,200),RGB(110,130,165),TR_SNOWPINE,RGB(34,100,72),RGB(100,66,40),AMB_SNOW,0},
 /*5 болото*/{"БОЛОТО",   RGB(70,92,72),RGB(146,164,112),RGB(170,190,150),RGB(70,92,72),RGB(94,124,52),RGB(70,56,40),RGB(50,40,30),RGB(90,100,80),RGB(64,74,58),TR_DEAD,RGB(84,72,52),RGB(90,140,60),AMB_NONE,0},
 /*6 горы  */{"ГОРЫ",     RGB(110,150,204),RGB(204,218,234),RGB(255,255,255),RGB(132,142,164),RGB(120,170,90),RGB(120,110,110),RGB(90,84,86),RGB(152,152,162),RGB(110,110,124),TR_PINE,RGB(46,112,92),RGB(90,64,44),AMB_NONE,0},
 /*7 вулкан*/{"ВУЛКАН",   RGB(90,20,24),RGB(244,112,40),RGB(150,60,50),RGB(64,22,24),RGB(74,58,58),RGB(48,38,40),RGB(34,26,28),RGB(84,62,66),RGB(52,38,42),TR_LAVA,RGB(60,40,46),RGB(255,120,30),AMB_ASH,0},
 /*8 кладб.*/{"КЛАДБИЩЕ", RGB(20,18,52),RGB(96,64,126),RGB(80,70,110),RGB(42,32,72),RGB(62,92,72),RGB(60,50,70),RGB(44,36,54),RGB(92,92,112),RGB(64,64,82),TR_DEAD,RGB(112,92,124),RGB(120,90,150),AMB_NONE,1},
 /*9 ледник*/{"ЛЕДНИК",   RGB(60,110,190),RGB(196,242,255),RGB(240,252,255),RGB(132,182,222),RGB(204,242,255),RGB(120,170,220),RGB(90,140,200),RGB(152,202,242),RGB(102,152,212),TR_CRYSTAL,RGB(150,230,255),RGB(226,252,255),AMB_SNOW,0},
 /*10 замок*/{"ЗАМОК",    RGB(10,6,26),RGB(76,22,64),RGB(60,30,70),RGB(42,16,52),RGB(72,52,82),RGB(44,34,56),RGB(30,22,40),RGB(82,72,102),RGB(52,46,72),TR_LAVA,RGB(70,46,80),RGB(200,60,120),AMB_ASH,1}
};

/* ===================================================================== */
/*  Состояние игры                                                        */
/* ===================================================================== */
typedef struct { uint32_t magic; int unlocked,coins,owned,equipped; int hats_owned,equipped_hat; } Save;
typedef struct { uint32_t magic; int unlocked,coins,owned,equipped; } LegacySave;
#define SAVE_MAGIC 0x50534831u
#define NHATS 6
static Save sv;
static char save_path[260]="save.dat";
static void save_game(void){ FILE *f=fopen(save_path,"wb"); if(f){ fwrite(&sv,sizeof sv,1,f); fclose(f);} }
static void load_game(void){
    FILE *f=fopen(save_path,"rb"); LegacySave old;
    memset(&sv,0,sizeof sv); sv.magic=SAVE_MAGIC; sv.unlocked=1; sv.owned=1; sv.equipped=0; sv.hats_owned=1; sv.equipped_hat=0;
    if(f){
        if(fread(&old,sizeof old,1,f)==1 && old.magic==SAVE_MAGIC && old.unlocked>=1 && old.unlocked<=NLEVELS && old.equipped>=0 && old.equipped<NWEAPONS){
            sv.unlocked=old.unlocked; sv.coins=old.coins; sv.owned=old.owned; sv.equipped=old.equipped;
            { int extra[2]; if(fread(extra,sizeof(int),2,f)==2){
                if(extra[0]>=1) sv.hats_owned=extra[0] | 1;
                if(extra[1]>=0 && extra[1]<NHATS && (sv.hats_owned&(1<<extra[1]))) sv.equipped_hat=extra[1];
            }}
        }
        fclose(f);
    }
    /* Защита от повреждённого/старого слота: только один валидный индекс. */
    if(sv.equipped_hat<0 || sv.equipped_hat>=NHATS || !(sv.hats_owned&(1<<sv.equipped_hat))) sv.equipped_hat=0;
    sv.hats_owned |= 1;
} 

enum { ST_SPLASH,ST_MENU,ST_LEVELS,ST_SHOP,ST_WARDROBE,ST_PLAY,ST_PAUSE,ST_DEAD,ST_WIN };
static int state=ST_MENU, frame_ctr=0, splash_t=0;
static uint32_t held=0,pressed=0,prev_held=0;

typedef struct { float x,y,vx,vy; int w,h,onG; } Body;

/* ---- уровень ---- */
static uint8_t hts[512];
static int lvl_cols=160, cur_lv=1, menu_mode=1, boss_lvl=0;
static float lvl_w=2560, cam=0;
static int shake=0;
static const Theme *th=&TH[0];

static int col_h(int c){
    if(menu_mode) return 0;
    if(c<0) c=0; if(c>=lvl_cols) c=lvl_cols-1;
    return hts[c];
}
static float surf_top(float x,int w){
    int c0=(int)(x/T), c1=(int)((x+w-0.01f)/T), m=0;
    for(int c=c0;c<=c1;c++){ int h=col_h(c); if(h>m) m=h; }
    return (float)(GROUND_Y-m*T);
}
static void put_cols(int *c,int h,int n){ while(n-->0 && *c<lvl_cols) hts[(*c)++]=(uint8_t)h; }
static void gen_level(int lv){
    uint32_t keep=rng_s; rng_s=(uint32_t)(lv+3)*2654435761u+977u;
    boss_lvl=(lv==5||lv==10);
    lvl_cols=160+12*lv; if(lvl_cols>480) lvl_cols=480;
    memset(hts,0,sizeof hts);
    int reserve=boss_lvl?44:22, c=14;
    int maxpeak=2+(lv>=3)+(lv>=6)+(lv>=8);
    while(c<lvl_cols-reserve-6){
        put_cols(&c,0,5+rnd(8));
        if(c>=lvl_cols-reserve-6) break;
        int peak=1+rnd(maxpeak), h=0;
        while(h<peak){ int st=(rnd(5)==0&&peak-h>=2)?2:1; h+=st; put_cols(&c,h,1+rnd(3)); }
        put_cols(&c,peak,2+rnd(6));
        while(h>0){ int st=(rnd(5)==0&&h>=2)?2:1; h-=st; put_cols(&c,h,1+rnd(3)); }
    }
    for(c=lvl_cols-reserve;c<lvl_cols;c++) hts[c]=0;
    lvl_w=(float)(lvl_cols*T);
    rng_s=keep;
}

/* ---- сущности ---- */
static Body P;
static int p_hp=PLAYER_MAXHP,p_dir=1,p_inv=0,p_cd=0,p_anim=0,p_dying=0,p_dt=0,wname_t=0,p_shoot_t=0,p_land_t=0;

typedef struct { Body b; int type,hp,maxhp,active,dir,t,flash,cd,air,boss; float sp; } Enemy;
typedef struct { float x,y,vx,vy; int life,dmg,pierce,rocket,active; uint32_t col,hit; } Bullet;
typedef struct { float x,y,vx,vy; int life,active,size; uint32_t col; } EProj;
typedef struct { float x,y,vx,vy; int life; uint32_t col; } Part;
typedef struct { float x,y; int t,val; } Popup;
typedef struct { float x,y; int t; } Expl;
static Enemy E[MAXE]; static Bullet BL[MAXB]; static EProj EP[MAXEP]; static Part PT[MAXP];
static Popup PU[MAXPOP]; static Expl EX[MAXEX];

static int level_t=0,spawn_t=0,kills=0,earned=0,win_t=0,boss_active=0,boss_dead=0,boss_msg=0;
static float cam_lock=0,flag_x=0;
static int pause_sel=0,menu_sel=0,lvl_sel=0,shop_sel=0,hat_sel=0,dead_t=0;
static float menu_cam=0;
static float amb_x[40],amb_y[40],amb_v[40];

enum { T_SLIME,T_GOBLIN,T_SKEL,T_MUSH,T_GHOST,T_IMP,T_GOLEM,T_BOSS };
typedef struct { const char *const *spr; int sh,w,h,hp; float sp; int fly; } EType;
#define ES(a) a,(int)(sizeof(a)/sizeof((a)[0]))
static const EType ET[8]={
 {ES(S_SLIME), 10, 9, 2,0.50f,0}, {ES(S_GOBLIN), 8,12, 3,0.85f,0},
 {ES(S_SKEL),  8,14, 4,0.70f,0}, {ES(S_MUSH), 10,12, 4,0.45f,0},
 {ES(S_GHOST),10,14, 3,0.60f,1}, {ES(S_IMP),   10,12, 4,0.90f,0},
 {ES(S_GOLEM),14,16,12,0.40f,0}, {ES(BOSS_ROWS),20,24,60,0.50f,0}
};
static const int LV_TYPES[NLEVELS][5]={
 {T_SLIME,T_SLIME,T_GOBLIN,-1,-1},
 {T_SLIME,T_GOBLIN,T_MUSH,-1,-1},
 {T_SKEL,T_GOBLIN,T_MUSH,-1,-1},
 {T_GOBLIN,T_SKEL,T_GHOST,-1,-1},
 {T_SLIME,T_MUSH,T_GHOST,-1,-1},
 {T_GOLEM,T_GOBLIN,T_MUSH,-1,-1},
 {T_IMP,T_SKEL,T_GOLEM,-1,-1},
 {T_GHOST,T_SKEL,T_IMP,-1,-1},
 {T_GHOST,T_GOLEM,T_IMP,T_SKEL,-1},
 {T_IMP,T_GOLEM,T_GHOST,T_SKEL,-1}
};

/* ===================================================================== */
/*  Физика                                                                */
/* ===================================================================== */
static int phys(Body *b,int step){
    int blocked=0;
    float nx=b->x+b->vx;
    if(nx<0) nx=0; if(nx>lvl_w-b->w) nx=lvl_w-b->w;
    float top=surf_top(nx,b->w), bot=b->y+b->h;
    if(bot>top+0.01f){
        float rise=bot-top;
        if(step&&b->onG&&rise<=T+0.5f){ b->x=nx; b->y=top-b->h; }
        else { blocked=1; b->vx=0; }
    } else b->x=nx;
    b->vy+=GRAV; if(b->vy>6.5f) b->vy=6.5f;
    b->y+=b->vy;
    top=surf_top(b->x,b->w);
    b->onG=0;
    if(b->vy>=0&&b->y+b->h>=top){ b->y=top-b->h; b->vy=0; b->onG=1; }
    return blocked;
}
static int overlap(float ax,float ay,float aw,float ah,float bx,float by,float bw,float bh){
    return ax<bx+bw&&ax+aw>bx&&ay<by+bh&&ay+ah>by;
}

/* ===================================================================== */
/*  Частицы и эффекты                                                     */
/* ===================================================================== */
static void burst(float x,float y,int n,uint32_t col,float spd){
    for(int i=0;i<MAXP&&n>0;i++) if(PT[i].life<=0){
        float a=(rnd(628))/100.0f, s=spd*(0.3f+rnd(100)/100.0f);
        PT[i].x=x; PT[i].y=y; PT[i].vx=cosf(a)*s; PT[i].vy=sinf(a)*s-0.6f; PT[i].life=18+rnd(18); PT[i].col=col; n--;
    }
}
static void popup(float x,float y,int val){
    for(int i=0;i<MAXPOP;i++) if(PU[i].t<=0){ PU[i].x=x; PU[i].y=y; PU[i].t=45; PU[i].val=val; return; }
}
static void add_eproj(float x,float y,float vx,float vy,int size,int life){
    for(int i=0;i<MAXEP;i++) if(!EP[i].active){
        EP[i].active=1; EP[i].x=x; EP[i].y=y; EP[i].vx=vx; EP[i].vy=vy; EP[i].size=size; EP[i].life=life; return;
    }
}
static void explode_at(float x,float y){
    for(int i=0;i<MAXEX;i++) if(EX[i].t<=0){ EX[i].x=x; EX[i].y=y; EX[i].t=14; break; }
    burst(x,y,34,RGB(255,160,40),2.8f); burst(x,y,18,RGB(255,240,160),2.2f);
    sfx(SFX_EXPLODE); shake=8;
}

/* ===================================================================== */
/*  Враги                                                                 */
/* ===================================================================== */
static uint32_t boss_ca(void){ return cur_lv>=10?RGB(160,44,76):RGB(116,176,92); }
static uint32_t boss_cq(void){ return cur_lv>=10?RGB(84,22,54):RGB(72,112,62); }

static Enemy *spawn_enemy(int type,float x){
    for(int i=0;i<MAXE;i++) if(!E[i].active){
        Enemy *e=&E[i]; const EType *t=&ET[type];
        memset(e,0,sizeof *e);
        e->active=1; e->type=type; e->b.w=t->w; e->b.h=t->h;
        e->b.x=x; if(e->b.x<0)e->b.x=0; if(e->b.x>lvl_w-t->w) e->b.x=lvl_w-t->w;
        e->hp=e->maxhp=t->hp+(cur_lv-1)/3; e->sp=t->sp*(1.0f+0.04f*cur_lv);
        e->dir=-1; e->cd=40+rnd(60);
        if(t->fly) e->b.y=30.0f+rnd(50); else e->b.y=surf_top(e->b.x,t->w)-t->h;
        if(type==T_BOSS){
            e->boss=1; e->maxhp=e->hp=(cur_lv>=10)?48:28; e->sp=(cur_lv>=10)?0.25f:0.22f; e->cd=220;
        }
        return e;
    }
    return NULL;
}
static void kill_enemy(Enemy *e){
    e->active=0; kills++; sv.coins+=COIN_PER_KILL; earned+=COIN_PER_KILL;
    popup(e->b.x+e->b.w/2-6,e->b.y-4,COIN_PER_KILL);
    sfx(SFX_KILL); sfx(SFX_COIN);
    uint32_t col=e->boss?boss_ca():RGB(255,230,160);
    burst(e->b.x+e->b.w/2,e->b.y+e->b.h/2,e->boss?60:16,col,e->boss?3.0f:2.0f);
    if(e->boss){ boss_dead=1; win_t=0; shake=20; sfx(SFX_EXPLODE); }
}
static void damage_enemy(Enemy *e,int dmg){
    e->hp-=dmg; e->flash=5; sfx(SFX_HIT);
    burst(e->b.x+e->b.w/2,e->b.y+e->b.h/2,4,RGB(255,255,255),1.4f);
    if(e->hp<=0) kill_enemy(e);
}
static void rocket_boom(float x,float y){
    explode_at(x,y);
    for(int i=0;i<MAXE;i++) if(E[i].active){
        float dx=E[i].b.x+E[i].b.w/2-x, dy=E[i].b.y+E[i].b.h/2-y;
        if(dx*dx+dy*dy<30.0f*30.0f) damage_enemy(&E[i],5);
    }
}

static void enemy_update(Enemy *e){
    Body *b=&e->b; const EType *t=&ET[e->type];
    float pxc=P.x+P.w/2, exc=b->x+b->w/2;
    e->dir=pxc>exc?1:-1; e->t++;
    if(e->flash>0) e->flash--;
    if(e->cd>0) e->cd--;
    switch(e->type){
    case T_GHOST:{
        b->x+=e->dir*e->sp;
        b->y+=(P.y-4-b->y)*0.012f+sinf(e->t*0.06f)*0.25f;
        if(b->y>GROUND_Y-b->h) b->y=GROUND_Y-b->h;
        break; }
    default:{
        int blocked;
        if(e->type==T_SLIME){
            if(b->onG){ b->vx=0; if(e->cd<=0){ b->vy=-3.4f; b->vx=e->dir*e->sp*2.4f; e->cd=50+rnd(30);} }
        } else if(e->type==T_BOSS){
            float spd=e->sp*((e->hp<e->maxhp/2)?1.15f:1.0f);
            if(b->onG) b->vx=e->dir*spd;
            if(e->cd<=0){
                /* Одна медленная атака вместо залпа и прыжка по игроку. */
                float ox=b->x+b->w/2, oy=b->y+8;
                float a0=atan2f((P.y+P.h/2)-oy,pxc-ox);
                add_eproj(ox,oy,cosf(a0)*(cur_lv>=10?0.42f:0.55f),sinf(a0)*(cur_lv>=10?0.42f:0.55f),5,300);
                sfx(SFX_BOSS);
                e->cd=((cur_lv>=10)?300:270)+rnd(35);
            }
        } else {
            if(b->onG) b->vx=e->dir*e->sp;
            if(e->type==T_IMP&&e->cd<=0&&fabsf(pxc-exc)<130){
                float ox=b->x+b->w/2,oy=b->y+4, a=atan2f((P.y+8)-oy,pxc-ox);
                add_eproj(ox,oy,cosf(a)*1.5f,sinf(a)*1.5f,4,160); e->cd=100+rnd(50);
            }
        }
        int was_air=!b->onG;
        blocked=phys(b,1);
        if(blocked&&b->onG&&e->type!=T_SLIME) b->vy=-4.8f;
        if(e->type==T_BOSS){
            if(!b->onG) e->air=1;
            else if(e->air){ e->air=0; (void)was_air; shake=3; }
        }
        break; }
    }
    (void)t;
}

/* ===================================================================== */
/*  Игрок                                                                 */
/* ===================================================================== */
static void hurt_player(void){
    if(p_inv>0||p_dying) return;
    p_hp--; p_inv=90; sfx(SFX_HURT); shake=6;
    burst(P.x+P.w/2,P.y+10,10,RGB(244,237,185),2.0f);
    P.vy=-2.4f; P.vx=-p_dir*2.4f;
    if(p_hp<=0){ p_dying=1; p_dt=0; P.vy=-4.5f; sfx(SFX_DIE); music(-1);
        burst(P.x+P.w/2,P.y+10,40,RGB(244,237,185),3.0f); burst(P.x+P.w/2,P.y+10,16,RGB(200,60,50),2.5f); }
}
static void fire_weapon(void){
    const Weapon *w=&WP[sv.equipped];
    int gw=gun_w(sv.equipped);
    float mx=p_dir>0?P.x+9+gw:P.x+3-gw, my=P.y+13;
    float base=p_dir>0?0.0f:PI_F;
    if(held&PSP_CTRL_UP) base+=(p_dir>0?-0.7f:0.7f);
    for(int i=0;i<w->pellets;i++){
        float a=base;
        if(w->pellets>1) a+=w->spread*((float)i/(w->pellets-1)*2.0f-1.0f);
        else if(w->spread>0) a+=w->spread*(rnd(100)/50.0f-1.0f);
        for(int k=0;k<MAXB;k++) if(!BL[k].active){
            Bullet *b=&BL[k]; b->active=1; b->x=mx; b->y=my; b->vx=cosf(a)*w->speed; b->vy=sinf(a)*w->speed;
            b->life=w->life; b->dmg=w->dmg; b->pierce=w->pierce; b->rocket=w->rocket; b->col=w->col; b->hit=0; break;
        }
    }
    sfx(w->sfxid);
    burst(mx,my,2,RGB(255,230,120),1.2f);
}
static void switch_weapon(int d){
    int w=sv.equipped;
    for(int i=0;i<NWEAPONS;i++){ w=(w+d+NWEAPONS)%NWEAPONS; if(sv.owned&(1<<w)) break; }
    if(w!=sv.equipped){ sv.equipped=w; wname_t=90; sfx(SFX_SELECT); }
}

/* ===================================================================== */
/*  Запуск уровня                                                         */
/* ===================================================================== */
static void init_amb(void){
    for(int i=0;i<40;i++){ amb_x[i]=(float)rnd(SW); amb_y[i]=(float)rnd(SH); amb_v[i]=0.3f+rnd(100)/100.0f; }
}
static void start_level(int lv){
    cur_lv=lv; menu_mode=0; th=&TH[lv]; gen_level(lv);
    memset(E,0,sizeof E); memset(BL,0,sizeof BL); memset(EP,0,sizeof EP);
    memset(PT,0,sizeof PT); memset(PU,0,sizeof PU); memset(EX,0,sizeof EX);
    memset(&P,0,sizeof P); P.w=12; P.h=22; P.x=40; P.y=GROUND_Y-P.h;
    p_hp=PLAYER_MAXHP; p_dir=1; p_inv=60; p_cd=0; p_dying=0; p_dt=0; wname_t=120; p_shoot_t=0; p_land_t=0;
    level_t=0; spawn_t=90; kills=0; earned=0; boss_active=0; boss_dead=0; boss_msg=0; win_t=0; cam=0; shake=0;
    flag_x=(float)((lvl_cols-8)*T); cam_lock=0;
    init_amb();
    state=ST_PLAY; music(lv);
}
static void enter_menu(void){
    menu_mode=1; th=&TH[0]; state=ST_MENU; menu_sel=0; music(0); init_amb(); save_game();
}

/* ===================================================================== */
/*  Обновление игры                                                       */
/* ===================================================================== */
static void spawn_logic(void){
    if(boss_lvl&&!boss_active&&!boss_dead&&P.x>(lvl_cols-36)*T){
        boss_active=1; boss_msg=150; cam_lock=cam;
        Enemy *e=spawn_enemy(T_BOSS,fminf(lvl_w-40.0f,cam+SW+12.0f)); (void)e;
        music(11); sfx(SFX_BOSS); shake=8;
        for(int i=0;i<MAXE;i++) if(E[i].active&&!E[i].boss){ E[i].active=0; }
        return;
    }
    if(boss_active||boss_dead) return;
    if(P.x>flag_x-60) return;
    if(--spawn_t>0) return;
    int alive=0; for(int i=0;i<MAXE;i++) if(E[i].active) alive++;
    int maxalive=3+cur_lv/2+(cur_lv>=8);
    int base=120-cur_lv*7; if(base<50) base=50;
    spawn_t=base/2+rnd(base);
    if(alive>=maxalive) return;
    int n=0; while(n<5&&LV_TYPES[cur_lv-1][n]>=0) n++;
    int type=LV_TYPES[cur_lv-1][rnd(n)];
    float x;
    if(cam>200&&rnd(4)==0) x=cam-ET[type].w-6; else x=cam+SW+8;
    if(x<0||x>lvl_w-40) return;
    spawn_enemy(type,x);
}

static void update_play(void){
    level_t++;
    if(pressed&PSP_CTRL_START){ state=ST_PAUSE; pause_sel=0; return; }
    if(wname_t>0) wname_t--;
    if(p_inv>0) p_inv--;

    /* ----- игрок ----- */
    if(!p_dying){
        float tvx=0;
        if(held&PSP_CTRL_LEFT){ tvx=-1.5f; p_dir=-1; }
        if(held&PSP_CTRL_RIGHT){ tvx=1.5f; p_dir=1; }
        P.vx+=(tvx-P.vx)*0.5f; if(tvx==0&&fabsf(P.vx)<0.1f) P.vx=0;
        if((pressed&PSP_CTRL_CROSS)&&P.onG){ P.vy=-4.8f; sfx(SFX_JUMP); burst(P.x+P.w/2,P.y+P.h,5,RGB(210,195,160),0.9f); P.onG=0; }
        if(P.vy<-2.0f&&!(held&PSP_CTRL_CROSS)) P.vy=-2.0f;
        phys(&P,1);
        if(boss_active&&P.x<cam_lock+2) P.x=cam_lock+2;
        if(fabsf(P.vx)>0.3f&&P.onG){
            p_anim++;
            if((p_anim&7)==0) burst(P.x+P.w/2-P.vx*1.5f,P.y+P.h-1,2,RGB(190,170,130),0.55f);
        } else if(!P.onG) p_anim=8;
        if(p_cd>0) p_cd--;
        if((held&(PSP_CTRL_SQUARE|PSP_CTRL_CIRCLE))&&p_cd<=0){ fire_weapon(); p_cd=WP[sv.equipped].rate; }
        if(pressed&PSP_CTRL_LTRIGGER) switch_weapon(-1);
        if(pressed&PSP_CTRL_RTRIGGER) switch_weapon(1);
    } else {
        P.vx*=0.97f; phys(&P,0); p_dt++;
        if(p_dt%4==0) burst(P.x+6,P.y+10,1,RGB(244,237,185),1.0f);
        if(p_dt>=110){ state=ST_DEAD; dead_t=0; save_game(); }
    }

    /* ----- спавн / враги ----- */
    if(!p_dying) spawn_logic();
    for(int i=0;i<MAXE;i++) if(E[i].active){
        Enemy *e=&E[i]; enemy_update(e);
        if(!p_dying&&!e->boss&&overlap(P.x,P.y,P.w,P.h,e->b.x+1,e->b.y+1,e->b.w-2,e->b.h-2)) hurt_player();
    }

    /* ----- пули игрока ----- */
    for(int k=0;k<MAXB;k++) if(BL[k].active){
        Bullet *b=&BL[k];
        b->x+=b->vx; b->y+=b->vy; b->life--;
        int dead=0;
        if(b->life<=0||b->x<0||b->x>lvl_w||b->y<-10) dead=1;
        else if(b->y>surf_top(b->x,1)) dead=1;
        if(!dead) for(int i=0;i<MAXE;i++) if(E[i].active&&!(b->hit&(1u<<i))){
            Enemy *e=&E[i];
            if(overlap(b->x-1,b->y-1,3,3,e->b.x,e->b.y,e->b.w,e->b.h)){
                if(b->rocket){ dead=1; break; }
                damage_enemy(e,b->dmg);
                if(b->pierce) b->hit|=(1u<<i); else { dead=1; break; }
            }
        }
        if(dead){ if(b->rocket) rocket_boom(b->x,b->y); b->active=0; }
        else if(b->rocket&&(level_t&1)) burst(b->x,b->y,1,RGB(200,200,200),0.4f);
    }

    /* ----- снаряды врагов ----- */
    for(int k=0;k<MAXEP;k++) if(EP[k].active){
        EProj *p=&EP[k];
        p->x+=p->vx; p->y+=p->vy; p->life--;
        if(p->life<=0||p->x<-10||p->x>lvl_w+10||p->y>surf_top(p->x,1)+2){ p->active=0; burst(p->x,p->y,3,RGB(255,140,60),1.0f); continue; }
        if(!p_dying&&overlap(p->x-p->size/2,p->y-p->size/2,p->size,p->size,P.x,P.y,P.w,P.h)){ p->active=0; hurt_player(); }
    }

    /* ----- частицы, всплывашки, взрывы ----- */
    for(int i=0;i<MAXP;i++) if(PT[i].life>0){ PT[i].x+=PT[i].vx; PT[i].y+=PT[i].vy; PT[i].vy+=0.1f; PT[i].life--; }
    for(int i=0;i<MAXPOP;i++) if(PU[i].t>0){ PU[i].t--; PU[i].y-=0.4f; }
    for(int i=0;i<MAXEX;i++) if(EX[i].t>0) EX[i].t--;
    if(shake>0) shake--;
    if(boss_msg>0) boss_msg--;
    if(th->amb!=AMB_NONE) for(int i=0;i<40;i++){
        if(th->amb==AMB_SNOW){ amb_y[i]+=amb_v[i]*0.6f; amb_x[i]-=0.3f+amb_v[i]*0.2f; if(amb_y[i]>SH){amb_y[i]=0;amb_x[i]=(float)rnd(SW+40);} }
        else { amb_y[i]-=amb_v[i]*0.5f; amb_x[i]+=sinf((level_t+i*13)*0.05f)*0.3f; if(amb_y[i]<0){amb_y[i]=SH;amb_x[i]=(float)rnd(SW);} }
        if(amb_x[i]<0) amb_x[i]+=SW;
    }

    /* ----- камера ----- */
    float target=P.x+P.w/2-SW/2+p_dir*20;
    if(target<0) target=0; if(target>lvl_w-SW) target=lvl_w-SW;
    cam+=(target-cam)*0.12f;
    if(boss_active&&cam<cam_lock) cam=cam_lock;
    if(cam<0) cam=0; if(cam>lvl_w-SW) cam=lvl_w-SW;

    /* ----- победа ----- */
    int won=0;
    if(boss_lvl){ if(boss_dead){ win_t++; if(win_t==1) music(-1); if(win_t%6==0) burst(lvl_w-90+rnd(60),GROUND_Y-30+rnd(30),10,RGB(255,200,80),2.5f); if(win_t>140) won=1; } }
    else if(!p_dying&&P.x>=flag_x) won=1;
    if(won){
        state=ST_WIN; win_t=0; music(-1); sfx(SFX_WIN);
        if(cur_lv==sv.unlocked&&sv.unlocked<NLEVELS) sv.unlocked++;
        save_game();
    }
}

/* ===================================================================== */
/*  Рисование мира                                                        */
/* ===================================================================== */
static void draw_tree(int kind,int x,int y,int v){
    uint32_t A=th->tA,B=th->tB;
    switch(kind){
    case TR_ROUND:
        rect(x-2,y-10-v*3,4,10+v*3,B); rect(x+1,y-10-v*3,1,10+v*3,mix(B,RGB(0,0,0),70));
        circle(x+1,y-15-v*3,8,mix(A,RGB(0,0,0),70)); circle(x-5,y-11-v*3,5,mix(A,RGB(0,0,0),70)); circle(x+7,y-11-v*3,5,mix(A,RGB(0,0,0),70));
        circle(x,y-16-v*3,8,A); circle(x-6,y-12-v*3,5,A); circle(x+6,y-12-v*3,5,A);
        circle(x-3,y-19-v*3,3,mix(A,RGB(255,255,200),70));
        circle(x+4,y-15-v*3,3,mix(A,RGB(255,255,255),28));
        px(x-7,y-14-v*3,mix(A,RGB(255,255,180),75));
        px(x+7,y-10-v*3,mix(A,RGB(0,0,0),35));
        if((v&1)==0){ px(x-2,y-12-v*3,RGB(255,190,90)); px(x+5,y-18-v*3,RGB(255,190,90)); }
        break;
    case TR_PINE: case TR_SNOWPINE:{
        uint32_t dk=mix(A,RGB(0,0,0),80);
        rect(x-1,y-7,3,7,B);
        for(int i=0;i<3;i++){
            int top=y-30-v*4+i*8+(i?0:0);
            tri2(x,top,12,5+i*2+1,A,dk);
            if(kind==TR_SNOWPINE) tri2(x,top,5,2+i,RGB(250,252,255),RGB(206,222,244));
        }
        break; }
    case TR_CACTUS:{
        uint32_t dk=mix(A,RGB(0,0,0),80);
        rect(x-2,y-22-v*4,5,22+v*4,A); rect(x+1,y-22-v*4,2,22+v*4,dk);
        rect(x-8,y-14,6,3,A); rect(x-8,y-20-v*2,3,9+v*2,A);
        rect(x+3,y-10,5,3,A); rect(x+6,y-16,3,9,dk);
        break; }
    case TR_DEAD:
        rect(x-1,y-22-v*3,3,22+v*3,A);
        rect(x-5,y-13,4,2,A); rect(x-7,y-17,2,6,A); rect(x-9,y-18,2,2,A);
        rect(x+2,y-16,4,2,A); rect(x+5,y-21,2,7,A); rect(x+7,y-22,2,2,A);
        rect(x-2,y-24-v*3,2,3,A);
        rect(x-1,y-9,3,2,B); rect(x+3,y-17,2,2,B);
        break;
    case TR_CRYSTAL:
        tri2(x-6,y-14,14,3,A,B); tri2(x,y-26-v*4,26+v*4,5,A,B); tri2(x+6,y-17,17,4,A,B);
        rect(x-8,y-1,18,2,mix(A,RGB(255,255,255),100));
        break;
    case TR_LAVA:
        tri2(x-5,y-16,16,4,A,mix(A,RGB(0,0,0),100)); tri2(x+3,y-24-v*4,24+v*4,5,A,mix(A,RGB(0,0,0),100));
        rect(x-8,y-3,17,3,B); rect(x-4,y-5,8,2,mix(B,RGB(255,255,160),90));
        break;
    }
}


/* Декоративные детали в духе уютного 16-битного pixel-art:
   вся геометрия рисуется примитивами, без текстур и лишней памяти. */
static void draw_flower(int x,int y,int variant){
    uint32_t petal = variant==0?RGB(255,235,150):(variant==1?RGB(255,160,190):RGB(210,190,255));
    uint32_t leaf  = RGB(54,142,58);
    rect(x,y+2,1,3,RGB(62,112,48));
    rect(x-2,y+3,2,1,leaf); rect(x+1,y+4,2,1,mix(leaf,RGB(255,255,255),35));
    px(x,y,RGB(255,220,100)); px(x-1,y,petal); px(x+1,y,petal);
    px(x,y-1,petal); px(x,y+1,petal);
}
static void draw_ground_detail(int x,int y,uint32_t seed,int level){
    /* Камешки, травинки, цветы и маленькие грибочки — стабильны между кадрами. */
    int kind=(int)(seed%13u);
    uint32_t grass=mix(th->gtop,RGB(210,255,130),70);
    if(kind==0 || kind==5){
        rect(x,y,3,1,mix(th->rock,RGB(255,255,255),95));
        px(x+1,y-1,RGB(230,220,190));
    } else if(kind==1 || kind==8){
        rect(x,y-2,1,3,grass); rect(x+2,y-3,1,4,grass);
        px(x-1,y-1,mix(grass,RGB(255,255,255),55));
    } else if(kind==2 || kind==9){
        draw_flower(x+1,y-2,(int)((seed>>8)%3u));
    } else if(kind==3 && level!=3 && level!=7){
        rect(x,y-2,1,2,RGB(238,220,176));
        circle(x+1,y-3,2,RGB(198,112,92));
        px(x+1,y-4,RGB(255,220,180));
    } else if(kind==4){
        rect(x,y,4,2,mix(th->gbody,RGB(0,0,0),45));
        px(x+1,y-1,mix(th->gbody,RGB(255,255,255),65));
    } else if(kind==6){
        rect(x,y-1,1,2,grass); rect(x+1,y-2,1,3,grass); rect(x+2,y-1,1,2,grass);
    }
}
static void draw_ground_speckles(int x,int y,uint32_t seed){
    uint32_t a=mix(th->gbody,RGB(255,230,150),35);
    uint32_t b=mix(th->gbody,RGB(0,0,0),45);
    px(x+(int)(seed%11u),y+(int)((seed>>4)%8u),a);
    px(x+(int)((seed>>8)%12u),y+3+(int)((seed>>12)%8u),b);
    if((seed&3u)==0) px(x+(int)((seed>>16)%13u),y+11,a);
}

static void draw_world(float camx,int play){
    int cx=(int)camx;
    /* небо */
    for(int y=0;y<GROUND_Y+4;y+=4) rect(0,y,SW,4,mix(th->sky0,th->sky1,y*256/GROUND_Y));
    rect(0,GROUND_Y+4,SW,SH,th->sky1);
    /* солнце/луна */
    if(th->night){ circle(196,24,9,RGB(240,238,206)); circle(192,22,2,RGB(214,212,180)); circle(199,28,2,RGB(214,212,180)); 
        for(int i=0;i<26;i++){ int sx=(int)(hash2(i,77)%SW), sy=(int)(hash2(i,78)%70); if((frame_ctr/20+i)%7) px(sx,sy,RGB(255,255,220)); } }
    else if(th==&TH[7]) { circle(190,30,14,RGB(255,190,80)); circle(190,30,10,RGB(255,230,130)); }
    else { circle(200,22,11,mix(th->sky1,RGB(255,240,160),120)); circle(200,22,8,RGB(255,236,140)); }
    /* дальние горы */
    for(int sx=0;sx<SW;sx++){
        float wx=sx+camx*0.3f;
        int top=62+(int)(14*sinf(wx*0.035f)+8*sinf(wx*0.09f+1.3f)+5*sinf(wx*0.17f));
        rect(sx,top,1,GROUND_Y-top+4,th->far);
    }
    /* облака */
    for(int i=0;i<5;i++){
        float bx=fmodf(i*83.0f+frame_ctr*0.08f-camx*0.45f,SW+80.0f); if(bx<0) bx+=SW+80.0f; bx-=40.0f;
        int by=14+((i*37)%30);
        circle((int)bx,by,6,th->cloud); circle((int)bx+8,by-3,7,th->cloud); circle((int)bx+16,by,6,th->cloud); rect((int)bx,by,17,6,th->cloud);
        rect((int)bx+3,by-5,5,1,mix(th->cloud,RGB(255,255,255),70));
        rect((int)bx+10,by-7,4,1,mix(th->cloud,RGB(255,255,255),85));
        rect((int)bx+4,by+5,9,1,mix(th->cloud,RGB(120,150,180),24));
        if((i&1)==0) px((int)bx+17,by-2,mix(th->cloud,RGB(255,255,255),45));
    }
    /* земля */
    int c0=cx/T-1, c1=(cx+SW)/T+1;
    uint32_t grass_hi=mix(th->gtop,RGB(255,255,255),60);
    for(int c=c0;c<=c1;c++){
        int h=col_h(c); int x=c*T-cx; int top=GROUND_Y-h*T;
        if(h==0){
            rect(x,top,T,3,th->gtop); rect(x,top,T,1,grass_hi);
            rect(x,top+3,T,SH-top-3,th->gbody);
        } else {
            rect(x,top,T,3,th->gtop); rect(x,top,T,1,grass_hi);
            rect(x,top+3,T,GROUND_Y-top-3,th->rock);
            rect(x,GROUND_Y,T,SH-GROUND_Y,th->gbody);
            int hl=col_h(c-1), hr=col_h(c+1);
            if(hl<h) rect(x,top+3,2,(h-hl)*T-3,th->rockd);
            if(hr<h) rect(x+T-2,top+3,2,(h-hr)*T-3,th->rockd);
            for(int k=0;k<h;k++){ uint32_t hh=hash2(c,k+40); rect(x+(int)(hh%11)+2,top+7+k*T,3,2,th->rockd); rect(x+(int)((hh>>8)%9)+3,top+12+k*T,2,2,th->rockd); }
        }
        uint32_t hh=hash2(c,7);
        int gy=GROUND_Y+4;
        rect(x+(int)(hh%10),gy+(int)((hh>>4)%6),3,2,th->gdark);
        rect(x+(int)((hh>>8)%10),gy+8+(int)((hh>>12)%6),2,2,th->gdark);
        rect(x+(int)((hh>>16)%10),gy+16+(int)((hh>>20)%3),3,2,th->gdark);
        if(h==0 && (hh%3)==0){
            int gx=x+2+(int)((hh>>8)%8);
            uint32_t blade=mix(th->gtop,RGB(220,255,160),45);
            rect(gx,top-2,1,2,blade); rect(gx+2,top-3,1,3,blade);
        }
        /* тонкий слой камня добавляет глубину уступам */
        if(h>0){
            rect(x+2,top+5,T-4,1,mix(th->rock,RGB(255,255,255),28));
            for(int d=0;d<3;d++) draw_ground_speckles(x,top+8+d*13,hash2(c,d+120));
        } else {
            uint32_t deco=hash2(c,th==&TH[0]?17:cur_lv*97+17);
            /* Плотнее засаживаем землю: несколько независимых слоёв декора
               дают ощущение живого, вручную собранного пиксельного уровня. */
            if((deco%100u)<96u) draw_ground_detail(x+1+(int)((deco>>8)%11u),top,deco,cur_lv);
            if((deco%100u)<72u) draw_ground_detail(x+2+(int)((deco>>16)%10u),top+2,hash2(c,cur_lv+811),cur_lv);
            if((deco%100u)<38u) draw_ground_detail(x+1+(int)((deco>>20)%11u),top+4,hash2(c,cur_lv+1711),cur_lv);
            /* Тонкая линия света и тёплая тень делают травяной край объёмнее. */
            rect(x,top+1,T,1,mix(th->gtop,RGB(20,70,24),35));
            if((deco&7u)==0) rect(x+3,top+2,5,1,mix(th->gtop,RGB(255,255,180),55));
        }
    }
    /* деревья */
    for(int c=c0-2;c<=c1+2;c++){
        if(c<3) continue;
        if(play&&c>lvl_cols-9&&!(boss_lvl)) continue;
        uint32_t hh=hash2(c,th==&TH[0]?1:cur_lv*31);
        if((hh%100)<26){
            int h=col_h(c);
            if(h>0 && (hh>>12)%3) continue;
            int x=c*T+(int)((hh>>8)%12)+2-cx, y=GROUND_Y-h*T+3;
            draw_tree(th->tree,x,y,(int)((hh>>20)&1));
        }
    }
    /* Передний план: кустики, папоротники, цветы и высокие травы.
       Несколько планов и блики делают окружение заметно богаче. */
    for(int i=0;i<92;i++){
        uint32_t seed=hash2(i,cur_lv+301);
        int wx=(int)(seed%(uint32_t)(SW+48))-24;
        int gx=(wx-(cx%(SW+48))+SW+48)%(SW+48)-24;
        int gy=GROUND_Y+1+(int)(hash2(i,cur_lv+302)%7u);
        uint32_t fg=mix(th->gtop,RGB(18,48,22),72);
        if(i%4==0){
            rect(gx,gy,1,4,fg); rect(gx+1,gy-2,1,5,mix(fg,RGB(190,230,110),45));
            rect(gx+2,gy,1,3,fg); px(gx+1,gy-3,mix(th->gtop,RGB(240,255,170),75));
        } else if(i%4==1){
            rect(gx,gy+1,4,2,mix(fg,th->gtop,45));
            rect(gx+1,gy-1,2,2,mix(th->gtop,RGB(255,255,255),35));
            px(gx+2,gy-2,RGB(255,225,120));
        } else if(i%4==2){
            rect(gx,gy,1,3,fg); rect(gx+2,gy-1,1,4,fg); rect(gx+4,gy,1,3,fg);
            px(gx+1,gy-2,mix(th->gtop,RGB(255,255,180),55));
        } else if((seed&3u)==0){
            draw_flower(gx+2,gy,(int)((seed>>8)%3u));
        } else {
            rect(gx,gy+1,5,2,mix(th->gtop,RGB(0,0,0),30));
            px(gx+1,gy,RGB(210,225,130)); px(gx+3,gy,RGB(230,235,150));
        }
    }
    /* финишный флаг */
    if(play&&!boss_lvl){
        int fx=(int)flag_x-cx, fy=GROUND_Y;
        rect(fx,fy-42,2,42,RGB(230,230,240));
        int wv=(frame_ctr>>3)&1;
        rect(fx+2,fy-42,16,10,RGB(220,50,50)); rect(fx+2,fy-42+wv,16,1,RGB(255,120,120));
        rect(fx+4,fy-39,4,4,RGB(255,255,255));
        circle(fx+1,fy-43,2,RGB(255,215,60));
    }
    /* фоновые частицы */
    if(th->amb==AMB_SNOW) for(int i=0;i<40;i++) rect((int)amb_x[i],(int)amb_y[i],2,2,RGB(255,255,255));
    if(th->amb==AMB_ASH) for(int i=0;i<40;i++) rect((int)amb_x[i],(int)amb_y[i],2,2,(i&1)?RGB(255,150,50):RGB(255,210,120));
}

static void draw_hat(int x,int y,int sc,int id){
    static const uint32_t mainc[NHATS]={RGB(70,48,30),RGB(190,42,38),RGB(42,72,130),RGB(42,112,62),RGB(120,72,150),RGB(210,174,70)};
    static const uint32_t trim[NHATS]={RGB(235,190,90),RGB(255,210,100),RGB(190,225,255),RGB(220,240,150),RGB(245,190,255),RGB(255,245,180)};
    int xx=x-5*sc, yy=y+3*sc;
    uint32_t c=mainc[id%NHATS], a=trim[id%NHATS];
    if(id==0) return;
    if(id==1){ /* красная кепка */
        rect(xx+2*sc,yy,7*sc,2*sc,c); rect(xx+1*sc,yy+2*sc,10*sc,sc,c); rect(xx+7*sc,yy+2*sc,5*sc,sc,a);
    } else if(id==2){ /* синяя шапка */
        rect(xx+2*sc,yy,7*sc,3*sc,c); rect(xx+1*sc,yy+2*sc,9*sc,sc,c); rect(xx+4*sc,yy-2*sc,3*sc,2*sc,a);
    } else if(id==3){ /* лесной берет */
        rect(xx+2*sc,yy,8*sc,2*sc,c); rect(xx+1*sc,yy+2*sc,10*sc,sc,c); px(xx+8*sc,yy,a);
    } else if(id==4){ /* магическая шляпа */
        tri2(x,yy-5*sc,10*sc,7*sc,c,trim[id]); rect(xx+1*sc,yy+2*sc,11*sc,sc,c); rect(xx+5*sc,yy,2*sc,sc,a);
    } else { /* золотая корона */
        rect(xx+2*sc,yy+sc,8*sc,2*sc,c); rect(xx+1*sc,yy+2*sc,10*sc,sc,a);
        px(xx+2*sc,yy-1*sc,a); px(xx+5*sc,yy-2*sc,a); px(xx+9*sc,yy-1*sc,a);
    }
}
static void draw_hero(int x,int y,int dir,int anim,int fl,int sc,int weapon,int show_gun,int hat_id){
    int fr=(anim/5)&1;
    const char *const *rows=fr?HERO_B:HERO_A;
    int flip=(dir<0?F_H:0)|fl;
    if(P.onG && fabsf(P.vx)>0.3f) y+=(anim&4)?-1:0;
    if(p_land_t>0) y+=(p_land_t>3?1:0);
    spr(rows,22,x-2*sc,y,flip,0,0,sc);
    /* Скрываем базовый гребешок, когда надета любая шляпа.
       В экипировке хранится ровно один equipped_hat, поэтому шляпы
       физически не могут накладываться друг на друга. */
    if(hat_id>0){
        rect(x+1*sc,y+4*sc,11*sc,4*sc,PAL['c']);
    }
    draw_hat(x,y,sc,hat_id);
    if(show_gun){
        int gw=gun_w(weapon), gx,gy=y+12*sc;
        if(dir>0) gx=x+9*sc; else gx=x+(3-gw)*sc;
        spr(WP[weapon].spr,WP[weapon].sh,gx,gy,(dir<0?F_H:0)|(fl&F_V),0,0,sc);
        if(p_shoot_t>0 && show_gun){
            int fx=dir>0?gx+gun_w(weapon)*sc:gx-4*sc;
            int fy=gy+1*sc;
            circle(fx,fy,2*sc,RGB(255,190,70));
            circle(fx,fy,sc,RGB(255,250,190));
        }
    }
}

static void draw_enemy(Enemy *e,int cx){
    const EType *t=&ET[e->type];
    const char *const *rows=t->spr; int sh=t->sh;
    int bob=0;
    /* Разные циклы движения для типов противников: враги выглядят живее. */
    if(e->type==T_GHOST) bob=(int)(sinf(e->t*0.11f)*3.0f);
    else if(e->type==T_IMP) bob=(int)(sinf(e->t*0.16f)*1.5f);
    else if(e->type==T_SLIME && e->b.onG) bob=(e->t%48<7)?1:0;
    else if(e->type==T_GOLEM) bob=(int)(sinf(e->t*0.045f)*0.8f);
    else if(e->type==T_BOSS) bob=(int)(sinf(e->t*0.055f)*1.0f);
    int sw=(int)strlen(rows[0]);
    int sx=(int)e->b.x+(e->b.w-sw)/2-cx, sy=(int)e->b.y+e->b.h-sh+bob;
    int fl=(e->dir<0?F_H:0);
    if(e->flash>0) fl|=F_FLASH;
    if(e->type==T_GHOST) fl|=F_GHOST;
    /* Контактная тень помогает отделить спрайт от текстуры земли. */
    if(e->type!=T_GHOST && e->type!=T_BOSS)
        rect((int)(e->b.x-cx)-1,(int)(e->b.y+e->b.h),e->b.w+2,1,RGB(34,38,42));
    if(e->type==T_BOSS){
        int pulse=2+(int)((sinf(e->t*0.09f)+1.0f)*1.5f);
        circle(sx+sw/2,sy+sh/2,pulse,boss_cq());
        spr(rows,sh,sx,sy,fl,boss_ca(),boss_cq(),1);
    } else spr(rows,sh,sx,sy,fl,0,0,1);
    /* маленькая подсветка глаз у вулканных врагов не нужна */
}

static void draw_play(void){
    int sx=0,sy=0;
    if(shake>0){ sx=rnd(3)-1; sy=rnd(3)-1; }
    draw_world(cam,1);
    int cx=(int)cam;
    (void)sx;(void)sy;
    /* враги */
    for(int i=0;i<MAXE;i++) if(E[i].active) draw_enemy(&E[i],cx-sx);
    /* Тень привязана к поверхности земли, а не к спрайту: при прыжке герой
       уходит вверх, а тень остаётся под точкой приземления. */
    if(!p_dying){
        int gx=(int)(P.x+P.w*0.5f)-cx+sx;
        int gy=(int)surf_top(P.x,P.w);
        int lift=gy-(int)(P.y+P.h);
        int sw=lift>2?5:8;
        rect(gx-sw/2,gy+1,sw,1,RGB(35,38,43));
        if(sw>6) rect(gx-2,gy+2,5,1,RGB(54,58,62));
    }
    /* игрок */
    int blink=(p_inv>0&&!p_dying&&((p_inv>>2)&1));
    if(!blink){
        int fl=0; if(p_dying){ fl=F_V; if((p_dt>>2)&1) fl|=F_FLASH; }
        draw_hero((int)P.x-cx+sx,(int)P.y+sy,p_dir,p_anim,fl,1,sv.equipped,!p_dying,sv.equipped_hat);
    }
    /* пули */
    for(int k=0;k<MAXB;k++) if(BL[k].active){
        Bullet *b=&BL[k]; int x=(int)b->x-cx,y=(int)b->y;
        if(b->pierce){ for(int i=0;i<7;i++) px(x-(int)(b->vx*i*0.6f),y-(int)(b->vy*i*0.6f),i<4?RGB(255,255,255):b->col); rect(x-1,y-1,2,2,RGB(255,255,255)); }
        else if(b->rocket){ rect(x-2,y-1,5,3,RGB(220,220,230)); rect(x-3-(int)(b->vx>0?1:-1)*0,y,1,1,b->col); circle(x-(int)(b->vx*1.5f),y,1,b->col); }
        else { circle(x,y,3,mix(b->col,RGB(255,255,255),90)); rect(x-1,y-1,3,2,b->col); }
    }
    for(int k=0;k<MAXEP;k++) if(EP[k].active){
        EProj *p=&EP[k]; int x=(int)p->x-cx,y=(int)p->y,r=p->size/2;
        circle(x-(int)(p->vx*1.5f),y-(int)(p->vy*1.5f),r+1,RGB(170,70,42));
        circle(x,y,r,RGB(255,120,40)); circle(x,y,r>1?r-1:1,RGB(255,230,120));
    }
    for(int i=0;i<MAXEX;i++) if(EX[i].t>0){
        int r=4+(14-EX[i].t)*2; int x=(int)EX[i].x-cx,y=(int)EX[i].y;
        circle(x,y,r,RGB(255,150,40)); if(r>6) circle(x,y,r-5,RGB(255,230,120)); if(EX[i].t>8) circle(x,y,r/2,RGB(255,255,255));
    }
    for(int i=0;i<MAXP;i++) if(PT[i].life>0){
        int px0=(int)PT[i].x-cx, py0=(int)PT[i].y;
        int glow=PT[i].life>18;
        if(glow) px(px0-1,py0, mix(PT[i].col,RGB(255,255,255),100));
        rect(px0,py0,2,2,PT[i].col);
        if(glow && ((frame_ctr+i)&3)==0) px(px0,py0-1,RGB(255,245,190));
    }
    for(int i=0;i<MAXPOP;i++) if(PU[i].t>0){
        char s[16]; snprintf(s,sizeof s,"+%d",PU[i].val);
        text(s,(int)PU[i].x-cx,(int)PU[i].y,1,RGB(255,220,70));
    }
    /* ---- HUD ---- */
    for(int i=0;i<PLAYER_MAXHP;i++) spr(S_HEART,6,4+i*9,4,0,i<p_hp?RGB(235,56,64):RGB(60,60,72),0,1);
    { char s[16]; snprintf(s,sizeof s,"%d",sv.coins); int w=text_w(s,1);
      text(s,SW-6-w,4,1,RGB(255,236,140)); SPR(S_COIN,SW-w-14,4,0,0,0,1); }
    /* прогресс */
    { int bx=84,bw=72; rect(bx-1,4,bw+2,5,RGB(20,20,36)); rect(bx,5,bw,3,RGB(60,64,96));
      float pr=P.x/ (boss_lvl?(float)((lvl_cols-36)*T):flag_x); if(pr>1)pr=1;
      rect(bx,5,(int)(bw*pr),3,RGB(120,230,120)); rect(bx+(int)(bw*pr)-1,3,3,7,RGB(255,255,255));
      rect(bx+bw+2,2,1,8,RGB(230,230,240)); rect(bx+bw+3,2,4,3,RGB(220,50,50)); }
    /* Постоянная компактная подпись выбранного оружия внизу экрана. */
    { const char *wn=WP[sv.equipped].name; int ww=text_w(wn,1);
      rect((SW-(ww+34))/2,SH-12,ww+34,10,RGB(104,116,142));
      rect((SW-(ww+34))/2+1,SH-11,ww+32,8,RGB(18,22,34));
      text_raw("ОРУЖИЕ",(SW-(ww+34))/2+4,SH-10,1,RGB(160,180,210));
      text_raw(wn,(SW+34-ww)/2,SH-10,1,RGB(255,230,150)); }
    /* босс */
    if(boss_active&&!boss_dead){
        for(int i=0;i<MAXE;i++) if(E[i].active&&E[i].boss){
            int bw=140,bx=(SW-bw)/2; rect(bx-1,15,bw+2,8,RGB(20,16,28)); rect(bx,16,bw,6,RGB(80,20,30));
            rect(bx,16,bw*E[i].hp/E[i].maxhp,6,RGB(230,50,60));
            text_c(cur_lv>=10?"ТЕМНЫЙ ЛОРД":"ХОЗЯИН БОЛОТА",SW/2,25,1,RGB(255,220,220));
        }
    }
    if(boss_msg>0&&((boss_msg>>3)&1)) text_c("ВНИМАНИЕ! БОСС!",SW/2,40,2,RGB(255,80,80));
    /* заставка уровня */
    if(level_t<130){
        char s[32]; snprintf(s,sizeof s,"УРОВЕНЬ %d",cur_lv);
        int y=44-(level_t>100?(level_t-100):0);
        text_c(s,SW/2,y,2,RGB(255,255,255)); text_c(th->name,SW/2,y+20,1,RGB(255,236,140));
    }
}

/* ===================================================================== */
/*  Интерфейс меню                                                        */
/* ===================================================================== */
static void panel(int x,int y,int w,int h,uint32_t fill,uint32_t border){
    rect(x,y,w,h,border); rect(x+1,y+1,w-2,h-2,fill);
}
static void arrow(int x,int y,int dir,uint32_t col){
    for(int i=0;i<4;i++) rect(x+(dir>0?i:3-i),y+i,1,7-2*i,col);
}
static void button(const char *label,int cx,int y,int w,int h,int sel){
    int x=cx-w/2; int pulse=(frame_ctr>>3)&1;
    uint32_t fill=sel?RGB(255,196,56):RGB(36,40,72), bord=sel?(pulse?RGB(255,255,255):RGB(255,240,160)):RGB(140,150,196);
    rect(x+2,y+3,w,h,RGB(10,10,24));
    panel(x,y,w,h,fill,bord);
    if(sel){ rect(x+2,y+2,w-4,1,RGB(255,236,150)); arrow(x-8+(pulse?-1:0),y+h/2-3,1,RGB(255,255,255)); arrow(x+w+4+(pulse?1:0),y+h/2-3,-1,RGB(255,255,255)); }
    int tw=text_w(label,1);
    if(sel){ text_raw(label,cx-tw/2,y+(h-7)/2,1,RGB(40,20,10)); }
    else text(label,cx-tw/2,y+(h-7)/2,1,RGB(240,240,255));
}
static void icon(int kind,int x,int y){
    if(kind==0){ for(int i=0;i<7;i++){ rect(x+i,y+i,2,1,RGB(110,170,255)); rect(x+6-i,y+i,2,1,RGB(110,170,255)); } }
    else if(kind==1){ circle(x+4,y+3,3,RGB(255,100,100)); circle(x+4,y+3,1,RGB(24,24,40)); }
    else { rect(x,y,3,7,RGB(240,240,255)); rect(x+4,y,3,7,RGB(240,240,255)); }
}
static void hint(int ic,const char *s,int x,int y){ icon(ic,x,y); text(s,x+11,y,1,RGB(230,230,255)); }

static void draw_splash(void){
    rect(0,0,SW,SH,RGB(8,10,28));
    for(int y=0;y<SH;y+=4) rect(0,y,SW,1,RGB(15,20,43));
    for(int i=0;i<34;i++){
        int x=(i*67+13)%SW, y=(i*41+7)%SH;
        rect(x,y,((i%3)==0)?2:1,1,((frame_ctr+i*7)&16)?RGB(255,220,110):RGB(100,160,230));
    }
    /* пиксельная эмблема-перышко */
    circle(SW/2,37,19,RGB(35,48,82));
    circle(SW/2,35,15,RGB(255,194,62));
    circle(SW/2-5,31,4,RGB(255,238,170));
    rect(SW/2-2,39,12,3,RGB(235,90,42));
    text_c("DANYA81KYT_ART",SW/2,67,2,RGB(255,236,140));
    text_c("TEAM",SW/2,87,2,RGB(120,210,255));
    text_c("PRESENT",SW/2,108,1,RGB(235,240,255));
    if(((frame_ctr>>4)&1)==0) text_c("PRESS X TO CONTINUE",SW/2,124,1,RGB(160,190,230));
}

static void draw_menu(void){
    draw_world(menu_cam,0);
    int hx=SW/2-80; /* герой идёт по полю */
    draw_hero(hx,GROUND_Y-22+3,1,frame_ctr,0,1,sv.equipped,1,sv.equipped_hat);
    /* яркая пиксельная шапка */
    panel(23,5,194,27,RGB(22,34,62),RGB(255,196,56));
    text_c(GAME_TITLE,SW/2+1,12,2,RGB(8,8,12));
    text_c(GAME_TITLE,SW/2,10,2,RGB(218,38,48));
    const char *lab[4]={"ИГРАТЬ","УРОВНИ","МАГАЗИН","ГАРДЕРОБ"};
    for(int i=0;i<4;i++) button(lab[i],SW/2+30,38+i*22,88,18,menu_sel==i);
    char s[16]; snprintf(s,sizeof s,"%d",sv.coins); int w=text_w(s,1);
    text(s,SW-6-w,4,1,RGB(255,236,140)); SPR(S_COIN,SW-w-14,4,0,0,0,1);
}

static void draw_levels(void){
    draw_world(menu_cam,0); darken();
    text_c("УРОВНИ",SW/2,8,2,RGB(255,236,140));
    for(int i=0;i<NLEVELS;i++){
        int cx=24+(i%5)*40, cy=30+(i/5)*40, sel=(i==lvl_sel), open=(i+1<=sv.unlocked);
        uint32_t bord=sel?(((frame_ctr>>3)&1)?RGB(255,255,255):RGB(255,220,80)):RGB(120,130,170);
        rect(cx-(sel?2:0),cy-(sel?2:0),32+(sel?4:0),32+(sel?4:0),bord);
        const Theme *t=&TH[i+1];
        if(open){ for(int y=0;y<30;y+=3) rect(cx+1,cy+1+y,30,3,mix(t->sky0,t->sky1,y*256/30)); rect(cx+1,cy+22,30,9,t->gtop); rect(cx+1,cy+25,30,6,t->gbody);
            char s[8]; snprintf(s,sizeof s,"%d",i+1); text_c(s,cx+16,cy+6,2,RGB(255,255,255)); }
        else { rect(cx+1,cy+1,30,30,RGB(36,38,56)); SPR(S_LOCK,cx+12,cy+12,0,0,0,1); }
    }
    char s[64]; snprintf(s,sizeof s,"%d. %s",lvl_sel+1,TH[lvl_sel+1].name);
    text_c(s,SW/2,100,1,RGB(255,255,255));
    if(lvl_sel+1>sv.unlocked) text_c("ЗАКРЫТО",SW/2,111,1,RGB(255,120,120));
    else if(lvl_sel==4||lvl_sel==9) text_c("БОСС В КОНЦЕ",SW/2,111,1,RGB(255,160,120));
    hint(1,"НАЗАД",8,125); hint(0,"ИГРАТЬ",170,125);
}

static const char *WDESC[NWEAPONS]={"ОБЫЧНЫЙ","5 ДРОБИНОК","СКОРОСТРЕЛ","ПРОБИВАЕТ","ВЗРЫВ"};

/* Пиксельный торговец по референсу: пушистая чёрная птица,
   большие глаза, клюв/борода, металлическое ведро и ботинки. */
static void draw_shopkeeper(int x,int y){
    uint32_t fur=RGB(25,25,29), furhi=RGB(48,47,50), furlo=RGB(12,13,17);
    /* тень и ботинки */
    rect(x-17,y+39,36,3,RGB(12,16,24));
    rect(x-12,y+29,8,12,RGB(56,48,48)); rect(x+5,y+29,8,12,RGB(56,48,48));
    rect(x-14,y+38,12,5,RGB(48,42,44)); rect(x+4,y+38,13,5,RGB(48,42,44));
    rect(x-12,y+31,7,2,RGB(130,118,112)); rect(x+6,y+31,7,2,RGB(130,118,112));
    /* корпус и крылья */
    circle(x,y+15,19,furlo); circle(x,y+12,18,fur); circle(x-13,y+20,7,fur); circle(x+13,y+20,7,fur);
    circle(x-7,y+3,13,furhi); circle(x+7,y+3,13,furhi); circle(x,y+12,16,fur);
    for(int i=0;i<18;i++){
        int px0=x-14+(int)(hash2(i,51)%29u), py0=y-1+(int)(hash2(i,52)%29u);
        px(px0,py0,(i&1)?furhi:furlo);
    }
    /* глаза с выразительными бликами */
    circle(x-7,y+1,6,RGB(238,235,224)); circle(x+7,y+1,6,RGB(238,235,224));
    circle(x-7,y+2,3,RGB(8,7,7)); circle(x+7,y+2,3,RGB(8,7,7));
    px(x-8,y,RGB(255,255,255)); px(x+6,y,RGB(255,255,255));
    /* клюв и лохматая бородка */
    tri2(x,y+8,10,5,RGB(35,38,42),RGB(8,9,12));
    tri2(x,y+19,19,9,RGB(30,31,36),RGB(8,9,12));
    rect(x-4,y+12,8,2,RGB(19,20,24));
    /* ведро на голове */
    rect(x-15,y-21,30,17,RGB(76,82,84));
    rect(x-13,y-25,26,5,RGB(112,119,120));
    rect(x-15,y-21,5,16,RGB(54,59,61));
    rect(x-10,y-19,2,12,RGB(132,139,138));
    rect(x-17,y-5,34,3,RGB(42,47,49));
    rect(x-13,y-23,24,1,RGB(165,170,165));
}
static void draw_shop_bubble(void){
    /* Комиксное облачко с хвостиком, контрастная окантовка. */
    panel(143,17,88,39,RGB(250,246,220),RGB(20,22,30));
    tri2(178,58,12,7,RGB(250,246,220),RGB(20,22,30));
    text_c("ПРИВЕТ!",187,23,1,RGB(35,30,35));
    text_c("ЧТО ХОЧЕШЬ",187,33,1,RGB(35,30,35));
    text_c("КУПИТЬ?",187,43,1,RGB(170,48,38));
}
static void draw_shop(void){
    draw_world(menu_cam,0); darken();
    text_c("МАГАЗИН",SW/2,6,2,RGB(255,236,140));
    char s[32]; snprintf(s,sizeof s,"%d",sv.coins); int w=text_w(s,1);
    text(s,SW-6-w,8,1,RGB(255,236,140)); SPR(S_COIN,SW-w-14,8,0,0,0,1);
    for(int i=0;i<NWEAPONS;i++){
        int y=26+i*19, sel=(i==shop_sel);
        panel(8,y,128,17,sel?RGB(255,196,56):RGB(36,40,72),sel?RGB(255,255,255):RGB(120,130,170));
        text_raw(WP[i].name,14,y+5,1,sel?RGB(40,20,10):RGB(240,240,255));
        const char *st=NULL; uint32_t col=RGB(120,230,120);
        if(sv.equipped==i){ st="ВЫБРАНО"; }
        else if(sv.owned&(1<<i)){ st="ЕСТЬ"; }
        if(st){ text_raw(st,134-text_w(st,1)-4,y+5,1,sel?RGB(20,90,20):col); }
        else { snprintf(s,sizeof s,"%d",WP[i].price); int tw=text_w(s,1); text_raw(s,134-tw-4,y+5,1,sel?RGB(80,40,0):RGB(255,230,120)); SPR(S_COIN,134-tw-12,y+6,0,0,0,1); }
    }
    panel(144,59,88,62,RGB(28,32,60),RGB(120,130,170));
    draw_shop_bubble();
    draw_shopkeeper(188,78);
    /* Название и характеристики уже показаны в списке слева;
       не перекрываем ими ноги торговца — оставляем персонажа целиком. */
    hint(1,"НАЗАД",8,125);
    if(sv.owned&(1<<shop_sel)) hint(0,"ВЫБРАТЬ",164,125); else hint(0,"КУПИТЬ",170,125);
}

static const char *HAT_NAMES[NHATS]={"БЕЗ ШЛЯПЫ","КРАСНАЯ КЕПКА","СИНЯЯ ШАПКА","ЛЕСНОЙ БЕРЕТ","ВОЛШЕБНАЯ","ЗОЛОТАЯ КОРОНА"};
static const char *HAT_SHORT[NHATS]={"БЕЗ ШЛЯПЫ","КРАСНАЯ","СИНЯЯ","ЛЕСНОЙ БЕРЕТ","ВОЛШЕБНАЯ","КОРОНА"};
static const int HAT_PRICE[NHATS]={0,35,55,75,110,180};
static void draw_wardrobe(void){
    draw_world(menu_cam,0); darken();
    text_c("ГАРДЕРОБ",SW/2,6,2,RGB(255,225,150));
    { char s[24]; snprintf(s,sizeof s,"МОНЕТЫ %d",sv.coins); text(s,8,19,1,RGB(255,236,140)); }
    for(int i=0;i<NHATS;i++){
        int y=32+i*14, owned=(sv.hats_owned&(1<<i))!=0, sel=(i==hat_sel);
        panel(8,y,128,12,sel?RGB(104,58,40):RGB(30,34,60),sel?RGB(255,210,100):RGB(100,112,150));
        text_raw(HAT_SHORT[i],13,y+3,1,sel?RGB(255,245,210):RGB(230,235,255));
        if(sv.equipped_hat==i) text_raw("НАДЕТА",91,y+3,1,RGB(130,255,150));
        else if(owned) text_raw("ЕСТЬ",105,y+3,1,RGB(150,220,255));
        else { char q[12]; snprintf(q,sizeof q,"%d",HAT_PRICE[i]); text_raw(q,111-text_w(q,1),y+3,1,RGB(255,220,120)); SPR(S_COIN,114,y+3,0,0,0,1); }
    }
    panel(145,31,86,75,RGB(26,30,54),RGB(130,145,180));
    draw_hero(188,49,1,frame_ctr,0,2,sv.equipped,0,hat_sel);
    text_c(HAT_NAMES[hat_sel],188,88,1,RGB(255,255,255));
    if(sv.hats_owned&(1<<hat_sel)) text_c(sv.equipped_hat==hat_sel?"УЖЕ НАДЕТА":"МОЖНО НАДЕТЬ",188,99,1,RGB(150,240,170));
    else { char q[24]; snprintf(q,sizeof q,"ЦЕНА: %d",HAT_PRICE[hat_sel]); text_c(q,188,99,1,RGB(255,220,120)); }
    hint(1,"НАЗАД",8,125);
    hint(0,(sv.hats_owned&(1<<hat_sel))?"НАДЕТЬ":"КУПИТЬ",164,125);
}

static void draw_pause(void){
    darken();
    text_c("ПАУЗА",SW/2,24,3,RGB(255,255,255));
    button("ПРОДОЛЖИТЬ",SW/2,66,100,20,pause_sel==0);
    button("В МЕНЮ",SW/2,94,100,20,pause_sel==1);
}
static void draw_dead(void){
    draw_play(); darken();
    int pulse=(dead_t>20)?0:(20-dead_t);
    text_c("ПОГИБ",SW/2,30-pulse,4,RGB(230,50,56));
    char s[32]; snprintf(s,sizeof s,"УБИТО: %d",kills); text_c(s,SW/2,66,1,RGB(255,255,255));
    if(dead_t>25) button("В МЕНЮ",SW/2,88,90,22,1);
}
static void draw_win(void){
    draw_play(); darken();
    text_c(cur_lv==NLEVELS?"ИГРА ПРОЙДЕНА!":"ПОБЕДА!",SW/2,22,3,RGB(255,220,70));
    char s[48]; snprintf(s,sizeof s,"УБИТО: %d",kills); text_c(s,SW/2,60,1,RGB(255,255,255));
    snprintf(s,sizeof s,"МОНЕТЫ: +%d",earned); text_c(s,SW/2,72,1,RGB(255,236,140));
    if(cur_lv<NLEVELS) text_c("ОТКРЫТ СЛЕДУЮЩИЙ УРОВЕНЬ",SW/2,84,1,RGB(150,240,150));
    if(win_t>20) button("ДАЛЬШЕ",SW/2,100,90,20,1);
}

/* ===================================================================== */
/*  Главный игровой цикл                                                  */
/* ===================================================================== */
static void update_menus(void){
    if(state==ST_SPLASH){
        splash_t++;
        if((pressed&PSP_CTRL_CROSS)||splash_t>210){ state=ST_MENU; menu_cam=0; }
    } else if(state==ST_MENU){
        menu_cam+=0.6f;
        if(pressed&PSP_CTRL_UP){ menu_sel=(menu_sel+3)%4; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_DOWN){ menu_sel=(menu_sel+1)%4; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_CROSS){
            sfx(SFX_BUY);
            if(menu_sel==0) start_level(sv.unlocked);
            else if(menu_sel==1){ state=ST_LEVELS; lvl_sel=sv.unlocked-1; }
            else if(menu_sel==2){ state=ST_SHOP; shop_sel=sv.equipped; }
            else { state=ST_WARDROBE; hat_sel=sv.equipped_hat; }
        }
    } else if(state==ST_LEVELS){
        menu_cam+=0.6f;
        if(pressed&PSP_CTRL_LEFT){ lvl_sel=(lvl_sel+NLEVELS-1)%NLEVELS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_RIGHT){ lvl_sel=(lvl_sel+1)%NLEVELS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_UP){ lvl_sel=(lvl_sel+5)%NLEVELS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_DOWN){ lvl_sel=(lvl_sel+5)%NLEVELS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_CROSS){ if(lvl_sel+1<=sv.unlocked){ sfx(SFX_BUY); start_level(lvl_sel+1); } else sfx(SFX_DENY); }
        if(pressed&PSP_CTRL_CIRCLE){ state=ST_MENU; sfx(SFX_SELECT); }
    } else if(state==ST_SHOP){
        menu_cam+=0.6f;
        if(pressed&PSP_CTRL_UP){ shop_sel=(shop_sel+NWEAPONS-1)%NWEAPONS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_DOWN){ shop_sel=(shop_sel+1)%NWEAPONS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_CROSS){
            if(sv.owned&(1<<shop_sel)){ sv.equipped=shop_sel; sfx(SFX_SELECT); save_game(); }
            else if(sv.coins>=WP[shop_sel].price){ sv.coins-=WP[shop_sel].price; sv.owned|=(1<<shop_sel); sv.equipped=shop_sel; sfx(SFX_BUY); save_game(); }
            else sfx(SFX_DENY);
        }
        if(pressed&PSP_CTRL_CIRCLE){ state=ST_MENU; sfx(SFX_SELECT); save_game(); }
    } else if(state==ST_WARDROBE){
        menu_cam+=0.6f;
        if(pressed&PSP_CTRL_UP){ hat_sel=(hat_sel+NHATS-1)%NHATS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_DOWN){ hat_sel=(hat_sel+1)%NHATS; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_CROSS){
            if(sv.hats_owned&(1<<hat_sel)){ sv.equipped_hat=hat_sel; sfx(SFX_SELECT); save_game(); }
            else if(sv.coins>=HAT_PRICE[hat_sel]){ sv.coins-=HAT_PRICE[hat_sel]; sv.hats_owned|=(1<<hat_sel); sv.equipped_hat=hat_sel; sfx(SFX_BUY); save_game(); }
            else sfx(SFX_DENY);
        }
        if(pressed&PSP_CTRL_CIRCLE){ state=ST_MENU; sfx(SFX_SELECT); save_game(); }
    } else if(state==ST_PAUSE){
        if(pressed&(PSP_CTRL_UP|PSP_CTRL_DOWN)){ pause_sel^=1; sfx(SFX_SELECT); }
        if(pressed&PSP_CTRL_START){ state=ST_PLAY; }
        if(pressed&PSP_CTRL_CROSS){ if(pause_sel==0) state=ST_PLAY; else enter_menu(); }
    } else if(state==ST_DEAD){
        dead_t++;
        for(int i=0;i<MAXP;i++) if(PT[i].life>0){ PT[i].life--; }
        if(dead_t>25&&(pressed&(PSP_CTRL_CROSS|PSP_CTRL_CIRCLE))) { sfx(SFX_SELECT); enter_menu(); }
    } else if(state==ST_WIN){
        win_t++;
        if(win_t>20&&(pressed&(PSP_CTRL_CROSS|PSP_CTRL_CIRCLE))){
            sfx(SFX_SELECT); enter_menu();
            state=ST_LEVELS; lvl_sel=(cur_lv<NLEVELS)?cur_lv:NLEVELS-1; music(0);
        }
    }
}

static void game_init(void){
    init_sprites(); load_game(); init_amb();
    menu_mode=1; th=&TH[0]; menu_sel=0; music(0);
#ifdef HOST_TEST
    state=ST_MENU;
#else
    state=ST_SPLASH; splash_t=0;
#endif
}
static void game_frame(void){
    frame_ctr++;
    if(state==ST_PLAY) update_play(); else update_menus();
    switch(state){
        case ST_SPLASH: draw_splash(); break;
        case ST_MENU: draw_menu(); break;
        case ST_LEVELS: draw_levels(); break;
        case ST_SHOP: draw_shop(); break;
        case ST_WARDROBE: draw_wardrobe(); break;
        case ST_PLAY: draw_play(); break;
        case ST_PAUSE: draw_play(); draw_pause(); break;
        case ST_DEAD: draw_dead(); break;
        case ST_WIN: draw_win(); break;
    }
}

/* ===================================================================== */
/*  Платформа: PSP                                                        */
/* ===================================================================== */
#ifdef __PSP__
static uint8_t *edram;
static int back_idx=1;

static int exit_callback(int a1,int a2,void *c){ sceKernelExitGame(); return 0; }
static int callback_thread(SceSize args,void *argp){
    int cb=sceKernelCreateCallback("Exit Callback",exit_callback,NULL);
    sceKernelRegisterExitCallback(cb); sceKernelSleepThreadCB(); return 0;
}
static void setup_callbacks(void){
    int th_=sceKernelCreateThread("update_thread",callback_thread,0x11,0xFA0,0,0);
    if(th_>=0) sceKernelStartThread(th_,0,0);
}
static void present(void){
    uint32_t *vr=(uint32_t*)((uint32_t)(edram+back_idx*512*272*4)|0x40000000);
    for(int y=0;y<SH;y++){
        uint32_t *src=&fb[y*SW]; uint32_t *r0=vr+(y*2)*512, *r1=r0+512;
        for(int x=0;x<SW;x++){ uint32_t p=src[x]; r0[x*2]=p; r0[x*2+1]=p; r1[x*2]=p; r1[x*2+1]=p; }
    }
    sceDisplayWaitVblankStart();
    sceDisplaySetFrameBuf((void*)(edram+back_idx*512*272*4),512,PSP_DISPLAY_PIXEL_FORMAT_8888,PSP_DISPLAY_SETBUF_NEXTFRAME);
    back_idx^=1;
}
static void read_input(void){
    SceCtrlData d; sceCtrlPeekBufferPositive(&d,1);
    uint32_t b=d.Buttons;
    if(d.Lx<64) b|=PSP_CTRL_LEFT; if(d.Lx>192) b|=PSP_CTRL_RIGHT;
    if(d.Ly<64) b|=PSP_CTRL_UP;   if(d.Ly>192) b|=PSP_CTRL_DOWN;
    prev_held=held; held=b; pressed=held&~prev_held;
}
int main(int argc,char **argv){
    setup_callbacks();
    scePowerSetClockFrequency(333,333,166);
    if(argc>0&&argv[0]){
        strncpy(save_path,argv[0],sizeof(save_path)-16); save_path[sizeof(save_path)-16]=0;
        char *sl=strrchr(save_path,'/'); if(sl) sl[1]=0; else save_path[0]=0;
        strcat(save_path,"save.dat");
    }
    sceCtrlSetSamplingCycle(0); sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    edram=(uint8_t*)sceGeEdramGetAddr();
    sceDisplaySetMode(0,480,272);
    memset((void*)((uint32_t)edram|0x40000000),0,512*272*4*2);
    sceDisplaySetFrameBuf((void*)edram,512,PSP_DISPLAY_PIXEL_FORMAT_8888,PSP_DISPLAY_SETBUF_NEXTFRAME);
    game_init();
    int at=sceKernelCreateThread("audio",audio_thread,0x12,0x10000,PSP_THREAD_ATTR_USER,NULL);
    if(at>=0) sceKernelStartThread(at,0,NULL);
    for(;;){ read_input(); game_frame(); present(); }
    return 0;
}
#endif

/* ===================================================================== */
/*  Платформа: тест на ПК (только для проверки, на PSP не используется)   */
/* ===================================================================== */
#ifdef HOST_TEST
static uint32_t host_btn=0;
static void host_dump(const char *name){
    FILE *f=fopen(name,"wb"); if(!f) return; fprintf(f,"P6\n%d %d\n255\n",SW,SH);
    for(int i=0;i<SW*SH;i++){ uint32_t p=fb[i]; fputc(p&255,f); fputc((p>>8)&255,f); fputc((p>>16)&255,f); }
    fclose(f);
}
static void host_step(uint32_t btn){
    prev_held=held; held=btn; pressed=held&~prev_held; game_frame();
}
static int16_t abuf[AUDIO_BUF*2];
int main(int argc,char **argv){
    const char *scn=argc>1?argv[1]:"menu"; int lv=argc>2?atoi(argv[2]):1;
    strcpy(save_path,"/tmp/test_save.dat"); remove(save_path);
    game_init(); (void)host_btn;
    char nm[64];
    if(!strcmp(scn,"menu")){ for(int i=0;i<90;i++) host_step(0); host_dump("/tmp/menu.ppm"); host_step(PSP_CTRL_DOWN); host_step(0);
        for(int i=0;i<10;i++) host_step(0); host_dump("/tmp/menu2.ppm"); }
    else if(!strcmp(scn,"levels")){ sv.unlocked=4; host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_CROSS); host_step(0);
        for(int i=0;i<10;i++) host_step(0); host_dump("/tmp/levels.ppm"); }
    else if(!strcmp(scn,"shop")){ sv.coins=130; sv.owned|=2; host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_CROSS); host_step(0);
        host_step(PSP_CTRL_DOWN);host_step(0); for(int i=0;i<5;i++) host_step(0); host_dump("/tmp/shop.ppm"); }
    else if(!strcmp(scn,"wardrobe")){ sv.coins=250; host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_CROSS); host_step(0);
        host_step(PSP_CTRL_DOWN); host_step(0); host_step(PSP_CTRL_CROSS); host_step(0); host_dump("/tmp/wardrobe.ppm"); printf("wardrobe_state=%d hats=%d equipped_hat=%d coins=%d\n",state,sv.hats_owned,sv.equipped_hat,sv.coins); }
    else if(!strcmp(scn,"play")){
        sv.unlocked=10; sv.owned=31; sv.equipped=argc>3?atoi(argv[3]):0; start_level(lv);
        for(int f=0;f<1800;f++){
            uint32_t b=PSP_CTRL_RIGHT|PSP_CTRL_SQUARE; if((f/45)%2==0) b|=PSP_CTRL_CROSS; if(f%300>250) b|=PSP_CTRL_UP;
            if(state==ST_PLAY&&P.x>lvl_w-300&&!boss_lvl) P.x=lvl_w-300;
            host_step(b);
            if(f==10||f==60||f==300||f==900||f==1500){ snprintf(nm,sizeof nm,"/tmp/play_%d_%d.ppm",lv,f); host_dump(nm); }
            if(state!=ST_PLAY) break;
        }
        printf("state=%d hp=%d kills=%d coins=%d x=%.0f/%.0f\n",state,p_hp,kills,sv.coins,P.x,lvl_w);
    }
    else if(!strcmp(scn,"boss")){
        sv.unlocked=10; sv.owned=31; sv.equipped=argc>3?atoi(argv[3]):2; start_level(lv);
        P.x=lvl_w-36*T-20; 
        for(int f=0;f<4000;f++){
            uint32_t b=PSP_CTRL_SQUARE; 
            if(boss_active){ if(f%120<60) b|=PSP_CTRL_RIGHT; else b|=PSP_CTRL_LEFT; if(f%90==0) b|=PSP_CTRL_CROSS; }
            else b|=PSP_CTRL_RIGHT;
            if(getenv("GOD")){ p_hp=5; p_inv=5; }
            host_step(b);
            if(f==5||f==150||f==400||f==800||f==1200||f==1800||f==2500){ snprintf(nm,sizeof nm,"/tmp/boss_%d_%d.ppm",lv,f); host_dump(nm); }
            if(state!=ST_PLAY) break;
        }
        printf("state=%d hp=%d kills=%d bossdead=%d x=%.0f\n",state,p_hp,kills,boss_dead,P.x);
        for(int i=0;i<60;i++) host_step(0);
        snprintf(nm,sizeof nm,"/tmp/boss_%d_end.ppm",lv); host_dump(nm);
    }
    else if(!strcmp(scn,"dead")){
        sv.unlocked=3; start_level(3); P.x=300;
        for(int f=0;f<600;f++){ host_step(PSP_CTRL_LEFT); if(f==20||f==60) {snprintf(nm,sizeof nm,"/tmp/dead_%d.ppm",f);host_dump(nm);} if(f==10) p_hp=1; if(state==ST_DEAD&&dead_t>40) break; }
        host_dump("/tmp/dead_end.ppm"); printf("state=%d\n",state);
    }
    else if(!strcmp(scn,"win")){
        start_level(1); P.x=flag_x-30; for(int f=0;f<80;f++) host_step(PSP_CTRL_RIGHT);
        host_dump("/tmp/win.ppm"); printf("state=%d unlocked=%d\n",state,sv.unlocked);
        host_step(PSP_CTRL_CROSS); host_step(0); printf("after cross: state=%d lvl_sel=%d\n",state,lvl_sel);
        sv.coins=0; Save chk=sv; load_game(); printf("saved unlocked=%d\n",sv.unlocked); (void)chk;
    }
    else if(!strcmp(scn,"audio")){
        double rms=0; int clip=0; int cnt=0;
        for(int tr=0;tr<12;tr++){ music(tr); sfx(SFX_SHOT); sfx(SFX_KILL);
            for(int b=0;b<100;b++){ synth(abuf,AUDIO_BUF); for(int i=0;i<AUDIO_BUF*2;i++){ rms+=(double)abuf[i]*abuf[i]; cnt++; if(abuf[i]>=29000||abuf[i]<=-29000) clip++; } }
        }
        printf("rms=%.1f clip=%d\n",sqrt(rms/cnt),clip);
        music(1); FILE *f=fopen("/tmp/t1.raw","wb"); if(f){ for(int b=0;b<400;b++){ synth(abuf,AUDIO_BUF); fwrite(abuf,2,AUDIO_BUF*2,f);} fclose(f); }
    }
    return 0;
}
#endif
