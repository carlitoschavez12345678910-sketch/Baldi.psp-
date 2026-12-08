// Baldi PSP - v2: carga level.bin + texturas, colisiones simples contra paredes.
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

PSP_MODULE_INFO("BaldiPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH  512
#define SCR_WIDTH  480
#define SCR_HEIGHT 272
#define EYE_HEIGHT 4.0f
#define PLAYER_RADIUS 2.0f

typedef struct { float u, v; unsigned int color; float x, y, z; } TVertex;
typedef struct { int w, h; unsigned short *data; } Tex;
typedef struct { float x1, z1, x2, z2; } Seg;

static unsigned int __attribute__((aligned(16))) list[262144];

static char base[256] = "";
static int nmats = 0, nquads = 0, nseg = 0;
static float startx = 0, startz = 0;
static Tex *texs = NULL;
static TVertex *verts = NULL;
static int *mat_start = NULL, *mat_count = NULL;
static Seg *segs = NULL;

static int exit_callback(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int callback_thread(SceSize args, void *argp) {
    int cb = sceKernelCreateCallback("exit", exit_callback, NULL);
    sceKernelRegisterExitCallback(cb);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int t = sceKernelCreateThread("cb", callback_thread, 0x11, 0xFA0, 0, 0);
    if (t >= 0) sceKernelStartThread(t, 0, 0);
}

static unsigned char *read_file(const char *name, int *size) {
    char path[512];
    snprintf(path, sizeof(path), "%s%s", base, name);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)memalign(16, (n + 15) & ~15);
    if (!buf) { fclose(f); return NULL; }
    fread(buf, 1, n, f);
    fclose(f);
    if (size) *size = (int)n;
    return buf;
}

static int load_level(void) {
    int size = 0;
    unsigned char *d = read_file("level.bin", &size);
    if (!d || memcmp(d, "BLV1", 4) != 0) return 0;
    unsigned int *h = (unsigned int *)(d + 4);
    nmats = (int)h[0]; nquads = (int)h[1]; nseg = (int)h[2];
    memcpy(&startx, &h[3], 4); memcpy(&startz, &h[4], 4);
    startx = -startx;                       // Unity es zurdo: espejamos X

    const char *names = (const char *)(d + 24);
    unsigned char *q = d + 24 + nmats * 32;

    texs = (Tex *)calloc(nmats, sizeof(Tex));
    for (int i = 0; i < nmats; i++) {
        char fn[96];
        snprintf(fn, sizeof(fn), "tex/%.31s.tex", names + i * 32);
        int ts = 0;
        unsigned char *t = read_file(fn, &ts);
        if (t) {
            unsigned short w, hh;
            memcpy(&w, t, 2); memcpy(&hh, t + 2, 2);
            texs[i].w = w; texs[i].h = hh;
            texs[i].data = (unsigned short *)memalign(16, w * hh * 2);
            memcpy(texs[i].data, t + 4, w * hh * 2);
            free(t);
        }
    }

    mat_count = (int *)calloc(nmats, sizeof(int));
    mat_start = (int *)calloc(nmats, sizeof(int));
    for (int i = 0; i < nquads; i++) {
        unsigned short m; memcpy(&m, q + i * 84, 2);
        if (m < nmats) mat_count[m] += 6;
    }
    int total = 0;
    for (int i = 0; i < nmats; i++) { mat_start[i] = total; total += mat_count[i]; }
    verts = (TVertex *)memalign(16, total * sizeof(TVertex));
    int *fill = (int *)calloc(nmats, sizeof(int));
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (int i = 0; i < nquads; i++) {
        unsigned short m; memcpy(&m, q + i * 84, 2);
        if (m >= nmats) continue;
        float *f = (float *)(q + i * 84 + 4);
        for (int k = 0; k < 6; k++) {
            float *p = f + order[k] * 5;
            TVertex *o = &verts[mat_start[m] + fill[m]++];
            o->u = p[0]; o->v = 1.0f - p[1];
            o->color = texs[m].data ? 0xFFFFFFFF : 0xFFFF00FF;   // magenta = textura no cargada
            o->x = -p[2]; o->y = p[3]; o->z = p[4];
        }
    }
    free(fill);

    segs = (Seg *)malloc(sizeof(Seg) * (nseg > 0 ? nseg : 1));
    float *s = (float *)(q + nquads * 84);
    for (int i = 0; i < nseg; i++) {
        segs[i].x1 = -s[i*4+0]; segs[i].z1 = s[i*4+1];
        segs[i].x2 = -s[i*4+2]; segs[i].z2 = s[i*4+3];
    }
    free(d);
    sceKernelDcacheWritebackAll();
    return 1;
}

static void collide(float *px, float *pz, float r) {
    for (int it = 0; it < 2; it++) {
        for (int i = 0; i < nseg; i++) {
            float dx = segs[i].x2 - segs[i].x1, dz = segs[i].z2 - segs[i].z1;
            float l2 = dx * dx + dz * dz;
            if (l2 < 1e-6f) continue;
            float t = ((*px - segs[i].x1) * dx + (*pz - segs[i].z1) * dz) / l2;
            if (t < 0) t = 0; else if (t > 1) t = 1;
            float cx = segs[i].x1 + t * dx, cz = segs[i].z1 + t * dz;
            float ex = *px - cx, ez = *pz - cz;
            float d2 = ex * ex + ez * ez;
            if (d2 < r * r) {
                float d = sqrtf(d2);
                if (d > 1e-4f) { float k = (r - d) / d; *px += ex * k; *pz += ez * k; }
                else { *px += r; }
            }
        }
    }
}

static void init_gu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void *)0x88000, BUF_WIDTH);
    sceGuDepthBuffer((void *)0x110000, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH / 2), 2048 - (SCR_HEIGHT / 2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexWrap(GU_REPEAT, GU_REPEAT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

static void show_error(const char *msg) {
    // pantalla roja fija si falta algun archivo
    for (int i = 0; i < 600; i++) {
        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFF0000AA);
        sceGuClear(GU_COLOR_BUFFER_BIT);
        sceGuFinish(); sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    (void)msg;
}

int main(int argc, char **argv) {
    setup_callbacks();
    if (argc > 0 && argv[0]) {
        strncpy(base, argv[0], sizeof(base) - 1);
        char *sl = strrchr(base, '/');
        if (sl) *(sl + 1) = 0; else base[0] = 0;
    }
    init_gu();
    if (!load_level()) { show_error("level.bin no encontrado"); sceKernelExitGame(); return 0; }

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    float px = startx, pz = startz, yaw = (float)M_PI, pitch = 0;   // mirando hacia +Z
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        float lx = (pad.Lx - 128) / 128.0f;
        float ly = (pad.Ly - 128) / 128.0f;
        if (fabsf(lx) < 0.2f) lx = 0;
        if (fabsf(ly) < 0.2f) ly = 0;

        float speed = (pad.Buttons & PSP_CTRL_SQUARE) ? 0.42f : 0.25f;   // cuadrado = correr
        yaw -= lx * 0.05f;
        float fwd = -ly * speed, side = 0;
        if (pad.Buttons & PSP_CTRL_LTRIGGER) side -= speed * 0.8f;
        if (pad.Buttons & PSP_CTRL_RTRIGGER) side += speed * 0.8f;
        if (pad.Buttons & PSP_CTRL_UP)   pitch -= 0.02f;
        if (pad.Buttons & PSP_CTRL_DOWN) pitch += 0.02f;
        if (pitch > 0.6f) pitch = 0.6f;
        if (pitch < -0.6f) pitch = -0.6f;

        float fx = -sinf(yaw), fz = -cosf(yaw);
        float rx = cosf(yaw),  rz = -sinf(yaw);
        px += fx * fwd + rx * side;
        pz += fz * fwd + rz * side;
        collide(&px, &pz, PLAYER_RADIUS);

        sceGuStart(GU_DIRECT, list);
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGB);
        sceGuTexFilter(GU_NEAREST, GU_NEAREST);
        sceGuTexWrap(GU_REPEAT, GU_REPEAT);
        sceGuTexScale(1.0f, 1.0f);
        sceGuTexOffset(0.0f, 0.0f);
        sceGuClearColor(0xFF000000);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumPerspective(75.0f, 16.0f / 9.0f, 0.5f, 600.0f);

        sceGumMatrixMode(GU_VIEW);
        sceGumLoadIdentity();
        sceGumRotateX(pitch);
        sceGumRotateY(-yaw);
        ScePspFVector3 t = { -px, -EYE_HEIGHT, -pz };
        sceGumTranslate(&t);

        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();

        for (int m = 0; m < nmats; m++) {
            if (!mat_count[m]) continue;
            if (texs[m].data) {
                sceGuEnable(GU_TEXTURE_2D);
                sceGuTexMode(GU_PSM_5650, 0, 0, 0);
                sceGuTexImage(0, texs[m].w, texs[m].h, texs[m].w, texs[m].data);
                sceGuTexFlush();
                sceGuTexSync();
            } else {
                sceGuDisable(GU_TEXTURE_2D);
            }
            sceGumDrawArray(GU_TRIANGLES,
                            GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                            mat_count[m], 0, verts + mat_start[m]);
        }

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}
