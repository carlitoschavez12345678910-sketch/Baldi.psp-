#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <math.h>

PSP_MODULE_INFO("BaldiPSP", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define BUF_WIDTH  512
#define SCR_WIDTH  480
#define SCR_HEIGHT 272
#define MAX_VERTS  2048

typedef struct { unsigned int color; float x, y, z; } Vertex;

static unsigned int __attribute__((aligned(16))) list[262144];
static Vertex __attribute__((aligned(16))) scene[MAX_VERTS];
static int nverts = 0;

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

static void quad(float x0,float y0,float z0, float x1,float y1,float z1,
                 float x2,float y2,float z2, float x3,float y3,float z3, unsigned int c) {
    Vertex v[6] = {
        {c,x0,y0,z0},{c,x1,y1,z1},{c,x2,y2,z2},
        {c,x0,y0,z0},{c,x2,y2,z2},{c,x3,y3,z3}
    };
    for (int i = 0; i < 6 && nverts < MAX_VERTS; i++) scene[nverts++] = v[i];
}

static void box(float x,float y,float z, float w,float h,float d, unsigned int c) {
    float X=x+w, Y=y+h, Z=z+d;
    quad(x,y,Z, X,y,Z, X,Y,Z, x,Y,Z, c);
    quad(X,y,z, x,y,z, x,Y,z, X,Y,z, c - 0x00202020);
    quad(x,y,z, x,y,Z, x,Y,Z, x,Y,z, c - 0x00101010);
    quad(X,y,Z, X,y,z, X,Y,z, X,Y,Z, c - 0x00101010);
    quad(x,Y,Z, X,Y,Z, X,Y,z, x,Y,z, c + 0x00101010);
}

static void build_scene(void) {
    box(-10, -0.1f, -40, 20, 0.1f, 45, 0xFF7A8A7A);
    box(-10, 0, -40, 0.5f, 3, 45, 0xFFB0B0C8);
    box( 9.5f, 0, -40, 0.5f, 3, 45, 0xFFB0B0C8);
    box(-10, 0, -40, 20, 3, 0.5f, 0xFFA0A0D0);
    box(-2, 0, -15, 1, 1, 1, 0xFF3030FF);
    box( 3, 0, -25, 1, 1, 1, 0xFF30C0FF);
    sceKernelDcacheWritebackAll();
}

static void init_gu(void) {
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_8888, (void*)0, BUF_WIDTH);
    sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, (void*)0x88000, BUF_WIDTH);
    sceGuDepthBuffer((void*)0x110000, BUF_WIDTH);
    sceGuOffset(2048 - (SCR_WIDTH/2), 2048 - (SCR_HEIGHT/2));
    sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_DEPTH_TEST);
    sceGuShadeModel(GU_SMOOTH);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

int main(void) {
    setup_callbacks();
    init_gu();
    build_scene();

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    float px = 0, pz = 3, yaw = 0, pitch = 0;
    SceCtrlData pad;

    while (1) {
        sceCtrlReadBufferPositive(&pad, 1);
        float lx = (pad.Lx - 128) / 128.0f;
        float ly = (pad.Ly - 128) / 128.0f;
        if (fabsf(lx) < 0.2f) lx = 0;
        if (fabsf(ly) < 0.2f) ly = 0;

        yaw -= lx * 0.05f;
        float fwd = -ly * 0.15f, side = 0;
        if (pad.Buttons & PSP_CTRL_LTRIGGER) side -= 0.12f;
        if (pad.Buttons & PSP_CTRL_RTRIGGER) side += 0.12f;
        if (pad.Buttons & PSP_CTRL_UP)   pitch -= 0.02f;
        if (pad.Buttons & PSP_CTRL_DOWN) pitch += 0.02f;
        if (pitch > 0.6f) pitch = 0.6f;
        if (pitch < -0.6f) pitch = -0.6f;

        float fx = -sinf(yaw), fz = -cosf(yaw);
        float rx = cosf(yaw),  rz = -sinf(yaw);
        px += fx * fwd + rx * side;
        pz += fz * fwd + rz * side;
        if (px < -9.0f) px = -9.0f;
        if (px >  9.0f) px =  9.0f;
        if (pz < -39.0f) pz = -39.0f;
        if (pz >  4.0f) pz = 4.0f;

        sceGuStart(GU_DIRECT, list);
        sceGuClearColor(0xFFE0C080);
        sceGuClearDepth(0);
        sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);

        sceGumMatrixMode(GU_PROJECTION);
        sceGumLoadIdentity();
        sceGumPerspective(75.0f, 16.0f / 9.0f, 0.2f, 200.0f);

        sceGumMatrixMode(GU_VIEW);
        sceGumLoadIdentity();
        sceGumRotateX(pitch);
        sceGumRotateY(-yaw);
        ScePspFVector3 t = { -px, -1.5f, -pz };
        sceGumTranslate(&t);

        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();

        sceGumDrawArray(GU_TRIANGLES, GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D,
                        nverts, 0, scene);

        sceGuFinish();
        sceGuSync(0, 0);
        sceDisplayWaitVblankStart();
        sceGuSwapBuffers();
    }
    return 0;
}
