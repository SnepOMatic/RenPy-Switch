#include <switch.h>
#include <Python.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <locale.h>
#include <unistd.h>
#include <time.h>
#include <sys/stat.h>
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <EGL/egl.h>
#include <png.h>
#include "video_player.h"
#include "switch_live2d.h"
/* Compile the game picker straight into main.o via #include, instead of listing it
   as a separate CMake source. This sidesteps a mount/cmake-cache flake where CMake
   kept configuring without game_picker.c (undefined reference to game_picker_run at
   link). game_picker.c pulls in its own headers (zlib, dirent, ...). */
#include "game_picker.c"

#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
#include <malloc.h>

/* -------------------------------------------------------
   Globals
------------------------------------------------------- */

u64 cur_progid = 0;
AccountUid userID = {0};

/* -------------------------------------------------------
   Crash handler. Native crashes (in SDL/GL/Mesa/libnx) produce no Python
   traceback, and Ryujinx's GPU debug log shows only "Success", so dump the
   faulting program counter here. error_desc tells the fault type; PC/LR locate
   it (subtract the NRO load base, then addr2line on renpy-switch.elf). If this
   never fires but the app still dies, it's a hang (deadlock), not a crash.
------------------------------------------------------- */
__attribute__((aligned(16))) u8 __nx_exception_stack[0x1000];
u64 __nx_exception_stack_size = sizeof(__nx_exception_stack);

void __libnx_exception_handler(ThreadExceptionDump *ctx)
{
    printf("\n[main] *** GUEST CPU EXCEPTION (error_desc=0x%x) ***\n", (unsigned)ctx->error_desc);
    printf("[main]  PC = 0x%016lx\n", (unsigned long)ctx->pc.x);
    printf("[main]  LR = 0x%016lx\n", (unsigned long)ctx->lr.x);
    printf("[main]  SP = 0x%016lx\n", (unsigned long)ctx->sp.x);
    fflush(stdout);
}


/* Log the linked SDL3_image version. SDL3_image has no IMG_Init(): the decoders are
   fixed when it is built (build_sdl3_image_switch.sh enables PNG, JPG, WebP and AVIF),
   so the version is what tells builds apart in renpy_switch.log. */
static void log_image_support(void)
{
    int v = IMG_Version();
    printf("[img] SDL3_image %d.%d.%d (built against %d.%d.%d)\n",
           SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v),
           SDL_IMAGE_MAJOR_VERSION, SDL_IMAGE_MINOR_VERSION, SDL_IMAGE_MICRO_VERSION);
    fflush(stdout);
}


void show_logos(void)
{
    printf("=== Showing logos ===\n");
    
    // Инициализируем только то, что нужно для логотипов
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
        printf("SDL_InitSubSystem failed for logos: %s\n", SDL_GetError());
        return;
    }
    
    // Открываем все доступные контроллеры
    {
        int npads = 0;
        SDL_JoystickID *pads = SDL_GetGamepads(&npads);
        for (int i = 0; i < npads; i++) {
            SDL_Gamepad* controller = SDL_OpenGamepad(pads[i]);
            if (controller) {
                printf("Opened controller %d: %s\n", i, SDL_GetGamepadName(controller));
            }
        }
        SDL_free(pads);
    }
    
    // Создаем окно и рендерер для логотипов
    SDL_Window* logo_window = SDL_CreateWindow("Logos", 1280, 720, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL);
    
    if (!logo_window) {
        printf("SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
        return;
    }
    
    SDL_Renderer* logo_renderer = SDL_CreateRenderer(logo_window, NULL);
    
    if (!logo_renderer) {
        printf("SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(logo_window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
        return;
    }
    SDL_SetRenderVSync(logo_renderer, 1);
    
    // Загружаем логотипы
    SDL_Texture* logo1 = NULL;
    SDL_Texture* logo2 = NULL;
    
    // Пробуем разные пути для логотипов
    const char* possible_paths1[] = {
        "romfs:/nintendologo.png",
        "romfs:/Contents/nintendologo.png",
        "sdmc:/nintendologo.png",
        "nintendologo.png"
    };
    
    const char* possible_paths2[] = {
        "romfs:/startupmovie.gif",
        "romfs:/Contents/startupmovie.gif", 
        "sdmc:/startupmovie.gif",
        "startupmovie.gif"
    };
    
    // Загружаем первый логотип
    for (int i = 0; i < 4; i++) {
        logo1 = IMG_LoadTexture(logo_renderer, possible_paths1[i]);
        if (logo1) {
            printf("Loaded logo1 from: %s\n", possible_paths1[i]);
            break;
        }
    }
    
    // Загружаем второй логотип
    for (int i = 0; i < 4; i++) {
        logo2 = IMG_LoadTexture(logo_renderer, possible_paths2[i]);
        if (logo2) {
            printf("Loaded logo2 from: %s\n", possible_paths2[i]);
            break;
        }
    }
    
    // Если нет логотипов, выходим
    if (!logo1 && !logo2) {
        printf("No logos found, continuing without them\n");
        SDL_DestroyRenderer(logo_renderer);
        SDL_DestroyWindow(logo_window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
        return;
    }
    
    // Получаем размеры экрана
    int display_width, display_height;
    SDL_GetWindowSize(logo_window, &display_width, &display_height);
    printf("Display dimensions: %d x %d\n", display_width, display_height);
    
    // Получаем размеры логотипов
    float logo1_width = 0, logo1_height = 0;
    float logo2_width = 0, logo2_height = 0;
    
    if (logo1) {
        SDL_GetTextureSize(logo1, &logo1_width, &logo1_height);
        printf("Logo1 dimensions: %.0f x %.0f\n", logo1_width, logo1_height);
    }
    
    if (logo2) {
        SDL_GetTextureSize(logo2, &logo2_width, &logo2_height);
        printf("Logo2 dimensions: %.0f x %.0f\n", logo2_width, logo2_height);
    }
    
    // Позиции логотипов
    SDL_FRect logo1_rect = {0, 0, logo1_width, logo1_height}; // Левый верхний угол
    
    SDL_FRect logo2_rect = {
        display_width - logo2_width,    // Правый край
        display_height - logo2_height,  // Нижний край
        logo2_width,
        logo2_height
    };
    
    // Основной цикл отображения логотипов
    Uint64 start_time = SDL_GetTicks();
    bool running = true;
    bool skip_requested = false;
    
    while (running) {
        SDL_Event event;
        
        // Проверяем события
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
                case SDL_EVENT_QUIT:
                    running = false;
                    skip_requested = true;
                    break;
                    
                case SDL_EVENT_KEY_DOWN:
                    printf("Key pressed: %s\n", SDL_GetKeyName(event.key.key));
                    running = false;
                    skip_requested = true;
                    break;
                    
                case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
                    printf("Joystick button pressed: joystick=%u, button=%d\n", 
                           (unsigned)event.jbutton.which, event.jbutton.button);
                    running = false;
                    skip_requested = true;
                    break;
                    
                case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
                    printf("Controller button pressed: controller=%u, button=%d\n", 
                           (unsigned)event.gbutton.which, event.gbutton.button);
                    running = false;
                    skip_requested = true;
                    break;
                    
                case SDL_EVENT_JOYSTICK_ADDED:
                    if (SDL_IsGamepad(event.jdevice.which)) {
                        SDL_Gamepad* controller = SDL_OpenGamepad(event.jdevice.which);
                        if (controller) {
                            printf("Controller connected: %s\n", SDL_GetGamepadName(controller));
                        }
                    }
                    break;
                    
                case SDL_EVENT_JOYSTICK_REMOVED:
                    printf("Controller disconnected\n");
                    break;
            }
        }
        
        // Проверяем таймаут (3 секунды)
        if (!skip_requested && SDL_GetTicks() - start_time > 3000) {
            printf("3 seconds elapsed, exiting logos\n");
            running = false;
        }
        
        // Если запрошен пропуск, показываем черный экран и выходим
        if (skip_requested) {
            // Очищаем экран черным
            SDL_SetRenderDrawColor(logo_renderer, 0, 0, 0, 255);
            SDL_RenderClear(logo_renderer);
            SDL_RenderPresent(logo_renderer);
            
            // Короткая задержка для отображения черного экрана
            SDL_Delay(50);
            break;
        }
        
        // Очищаем экран
        SDL_SetRenderDrawColor(logo_renderer, 0, 0, 0, 255);
        SDL_RenderClear(logo_renderer);
        
        // Рисуем логотипы
        if (logo1) {
            SDL_RenderTexture(logo_renderer, logo1, NULL, &logo1_rect);
        }
        
        if (logo2) {
            SDL_RenderTexture(logo_renderer, logo2, NULL, &logo2_rect);
        }
        
        // Обновляем экран
        SDL_RenderPresent(logo_renderer);
        
        // Небольшая задержка для экономии CPU
        SDL_Delay(16);
    }
    
    printf("Logos displayed for %u ms\n", (unsigned)(SDL_GetTicks() - start_time));
    
    // Очищаем ресурсы логотипов
    if (logo1) SDL_DestroyTexture(logo1);
    if (logo2) SDL_DestroyTexture(logo2);
    
    // Уничтожаем рендерер и окно логотипов
    SDL_DestroyRenderer(logo_renderer);
    SDL_DestroyWindow(logo_window);
    
    // Закрываем все контроллеры
    {
        int npads = 0;
        SDL_JoystickID *pads = SDL_GetGamepads(&npads);
        for (int i = 0; i < npads; i++) {
            SDL_Gamepad *pad = SDL_GetGamepadFromID(pads[i]);
            if (pad) SDL_CloseGamepad(pad);
        }
        SDL_free(pads);
    }
    
    // Завершаем подсистемы, которые мы инициализировали
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
    
    // Важно: небольшая пауза для очистки
    printf("Pausing to let SDL clean up...\n");
    svcSleepThread(100000000ULL); // 100ms пауза
    
    printf("=== Logos finished ===\n");
}
/* -------------------------------------------------------
   _nx module (sleep)
------------------------------------------------------- */

static PyObject* py_nx_sleep(PyObject* self, PyObject* args)
{
    double seconds;
    if (!PyArg_ParseTuple(args, "d", &seconds))
        return NULL;

    uint64_t ns = (uint64_t)(seconds * 1000000000ULL);

    Py_BEGIN_ALLOW_THREADS
    svcSleepThread(ns);
    Py_END_ALLOW_THREADS

    Py_RETURN_NONE;
}

static PyMethodDef NxMethods[] = {
    {"sleep", py_nx_sleep, METH_VARARGS, "Sleep using svcSleepThread"},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef nx_module = {
    PyModuleDef_HEAD_INIT,
    "_nx",
    NULL,
    -1,
    NxMethods
};

PyMODINIT_FUNC PyInit__nx(void)
{
    return PyModule_Create(&nx_module);
}

/* -------------------------------------------------------
   _switch_splash module — boot splash + load progress

   Ren'Py's presplash draws to a software SDL surface, which the Switch's GL-only
   window cannot provide. Instead we render the splash image + a progress bar with an
   SDL_Renderer here (the same proven path show_logos() uses), driven from Python's
   presplash pump during script load. The window is fully torn down in end() BEFORE
   Ren'Py creates its GL window, so there is never a second window on the single
   nwindow and no SDL_Renderer/GL-context conflict (the reason the old adopt-window
   splash faulted).
------------------------------------------------------- */

static SDL_Window   *g_splash_win = NULL;
static SDL_Renderer *g_splash_ren = NULL;
static SDL_Texture  *g_splash_tex = NULL;
static int g_splash_w = 0, g_splash_h = 0;   /* window size */
static float g_tex_w = 0, g_tex_h = 0;        /* splash texture size */

static void splash_draw(double frac)
{
    if (!g_splash_ren) return;

    SDL_SetRenderDrawColor(g_splash_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_splash_ren);

    /* Splash image: contain-fit, centered (preserve aspect, no distortion). */
    if (g_splash_tex && g_tex_w > 0 && g_tex_h > 0) {
        float sx = g_splash_w / g_tex_w;
        float sy = g_splash_h / g_tex_h;
        float s  = sx < sy ? sx : sy;
        float dw = g_tex_w * s;
        float dh = g_tex_h * s;
        SDL_FRect dst = { (g_splash_w - dw) / 2, (g_splash_h - dh) / 2, dw, dh };
        SDL_RenderTexture(g_splash_ren, g_splash_tex, NULL, &dst);
    }

    /* Progress bar near the bottom. */
    int margin = g_splash_w / 8;
    int bar_w  = g_splash_w - 2 * margin;
    int bar_h  = 14;
    int bar_x  = margin;
    int bar_y  = g_splash_h - 60;

    SDL_SetRenderDrawColor(g_splash_ren, 40, 40, 40, 255);   /* track */
    SDL_FRect track = { (float)bar_x, (float)bar_y, (float)bar_w, (float)bar_h };
    SDL_RenderFillRect(g_splash_ren, &track);

    SDL_SetRenderDrawColor(g_splash_ren, 220, 220, 220, 255); /* fill */
    if (frac >= 0.0) {
        if (frac > 1.0) frac = 1.0;
        SDL_FRect fill = { (float)bar_x, (float)bar_y, (float)(bar_w * frac), (float)bar_h };
        SDL_RenderFillRect(g_splash_ren, &fill);
    } else {
        /* Indeterminate: a segment sliding back and forth (0->1->0 over 2s). */
        int seg = bar_w / 4;
        Uint32 t = (Uint32)(SDL_GetTicks() % 2000);
        double p = (t < 1000) ? (t / 1000.0) : (2.0 - t / 1000.0);
        SDL_FRect fill = { (float)(bar_x + (bar_w - seg) * p), (float)bar_y, (float)seg, (float)bar_h };
        SDL_RenderFillRect(g_splash_ren, &fill);
    }

    SDL_RenderPresent(g_splash_ren);
}

static PyObject* py_splash_start(PyObject* self, PyObject* args)
{
    const char *path = "romfs:/Contents/splash.png";
    if (!PyArg_ParseTuple(args, "|s", &path))
        return NULL;

    if (g_splash_win)
        return PyLong_FromLong(1);            /* already started */

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        printf("[splash] video init failed: %s\n", SDL_GetError()); fflush(stdout);
        return PyLong_FromLong(0);
    }

    /* SDL_WINDOW_OPENGL: the SDL3 Switch backend only brings up EGL for OpenGL windows
       (without it creation fails with "EGL not initialized"); the renderer is GLES2. */
    g_splash_win = SDL_CreateWindow("Splash", 1280, 720, SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL);
    if (!g_splash_win) {
        printf("[splash] window failed: %s\n", SDL_GetError()); fflush(stdout);
        return PyLong_FromLong(0);
    }
    g_splash_ren = SDL_CreateRenderer(g_splash_win, NULL);
    if (!g_splash_ren) {
        printf("[splash] renderer failed: %s\n", SDL_GetError()); fflush(stdout);
        SDL_DestroyWindow(g_splash_win); g_splash_win = NULL;
        return PyLong_FromLong(0);
    }
    SDL_GetWindowSize(g_splash_win, &g_splash_w, &g_splash_h);

    /* Prefer the selected game's gui/main_menu.png as the boot splash; fall back to
       the default romfs splash.png if the game doesn't ship one. */
    g_splash_tex = load_selected_game_splash(g_splash_ren);
    if (g_splash_tex) {
        printf("[splash] using selected game's gui/main_menu.png\n"); fflush(stdout);
    } else {
        g_splash_tex = IMG_LoadTexture(g_splash_ren, path);
    }
    if (g_splash_tex) {
        SDL_GetTextureSize(g_splash_tex, &g_tex_w, &g_tex_h);
    } else {
        printf("[splash] no game main_menu.png and no image at %s (%s); showing bar on black\n",
               path, SDL_GetError());
        fflush(stdout);
    }

    splash_draw(0.0);
    printf("[splash] started (%dx%d)\n", g_splash_w, g_splash_h); fflush(stdout);
    return PyLong_FromLong(1);
}

static PyObject* py_splash_pump(PyObject* self, PyObject* args)
{
    double frac = -1.0;
    if (!PyArg_ParseTuple(args, "|d", &frac))
        return NULL;

    /* Drain events so the OS doesn't flag us unresponsive during the long load. */
    SDL_Event ev;
    while (SDL_PollEvent(&ev)) { /* discard */ }

    splash_draw(frac);
    Py_RETURN_NONE;
}

static PyObject* py_splash_end(PyObject* self, PyObject* args)
{
    (void)self; (void)args;
    if (g_splash_tex) { SDL_DestroyTexture(g_splash_tex); g_splash_tex = NULL; }
    if (g_splash_ren) { SDL_DestroyRenderer(g_splash_ren); g_splash_ren = NULL; }
    if (g_splash_win) { SDL_DestroyWindow(g_splash_win);   g_splash_win = NULL; }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    svcSleepThread(100000000ULL);             /* 100ms settle, mirrors show_logos */
    printf("[splash] ended\n"); fflush(stdout);
    Py_RETURN_NONE;
}

static PyMethodDef SplashMethods[] = {
    {"start", py_splash_start, METH_VARARGS, "Create the boot splash window and show the image."},
    {"pump",  py_splash_pump,  METH_VARARGS, "Redraw the splash; arg is 0..1 progress, or <0 for indeterminate."},
    {"end",   py_splash_end,   METH_VARARGS, "Tear down the splash window before Ren'Py builds its GL window."},
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef splash_module = {
    PyModuleDef_HEAD_INIT, "_switch_splash", NULL, -1, SplashMethods
};

PyMODINIT_FUNC PyInit__switch_splash(void)
{
    return PyModule_Create(&splash_module);
}

/* -------------------------------------------------------
   _otrhlibnx module
------------------------------------------------------- */

static PyObject* commitsave(PyObject* self, PyObject* args)
{
    u64 total_size = 0;
    u64 free_size = 0;
    FsFileSystem* FsSave = fsdevGetDeviceFileSystem("save");

    if (!FsSave)
        Py_RETURN_NONE;

    FsSaveDataInfoReader reader;
    FsSaveDataInfo info;
    s64 total_entries = 0;
    Result rc = 0;

    fsdevCommitDevice("save");

    fsFsGetTotalSpace(FsSave, "/", &total_size);
    fsFsGetFreeSpace(FsSave, "/", &free_size);

    if (free_size < 0x800000)
    {
        u64 new_size = total_size + 0x800000;

        fsdevUnmountDevice("save");
        fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User);

        while (1)
        {
            rc = fsSaveDataInfoReaderRead(&reader, &info, 1, &total_entries);
            if (R_FAILED(rc) || total_entries == 0)
                break;

            if (info.save_data_type == FsSaveDataType_Account &&
                userID.uid[0] == info.uid.uid[0] &&
                userID.uid[1] == info.uid.uid[1] &&
                info.application_id == cur_progid)
            {
                fsExtendSaveDataFileSystem(
                    info.save_data_space_id,
                    info.save_data_id,
                    new_size,
                    0x400000
                );
                break;
            }
        }

        fsSaveDataInfoReaderClose(&reader);
        fsdevMountSaveData("save", cur_progid, userID);
    }

    Py_RETURN_NONE;
}

static PyObject* startboost(PyObject* self, PyObject* args)
{
    appletSetCpuBoostMode(ApmPerformanceMode_Boost);
    Py_RETURN_NONE;
}

static PyObject* disableboost(PyObject* self, PyObject* args)
{
    appletSetCpuBoostMode(ApmPerformanceMode_Normal);
    Py_RETURN_NONE;
}

static PyObject* restartprogram(PyObject* self, PyObject* args)
{
    appletRestartProgram(NULL, 0);
    Py_RETURN_NONE;
}

/* -------------------------------------------------------
   Memory Debug Function
------------------------------------------------------- */

void print_memory_status(void) {
    u64 mem_available = 0;
    u64 mem_used = 0;
    
    // Получаем информацию о системной памяти через SVC
    svcGetInfo(&mem_available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&mem_used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    
    // Получаем информацию о куче (Heap) newlib
    struct mallinfo mi = mallinfo();
    
    printf("\n=== MEMORY DEBUG INFO ===\n");
    printf("System Total:    %lu MB\n", mem_available / (1024 * 1024));
    printf("System Used:     %lu MB\n", mem_used / (1024 * 1024));
    printf("System Free:     %lu MB\n", (mem_available - mem_used) / (1024 * 1024));
    
    printf("Heap Arena:      %d MB\n", mi.arena / (1024 * 1024));
    printf("Heap In Use:     %d MB\n", mi.uordblks / (1024 * 1024));
    printf("Heap Free:       %d MB\n", mi.fordblks / (1024 * 1024));
    
    // Информация о разделе Save
    FsFileSystem* fs = fsdevGetDeviceFileSystem("save");
    if (fs) {
        u64 save_total = 0;
        u64 save_free = 0;
        fsFsGetTotalSpace(fs, "/", &save_total);
        fsFsGetFreeSpace(fs, "/", &save_free);
        printf("Save Total:      %lu MB\n", save_total / (1024 * 1024));
        printf("Save Free:       %lu MB\n", save_free / (1024 * 1024));
    } else {
        printf("Save FS:         NOT MOUNTED\n");
    }
    printf("==========================\n\n");
}

static PyObject* py_mem_info(PyObject* self, PyObject* args)
{
    print_memory_status();
    Py_RETURN_NONE;
}

static PyMethodDef OtrhMethods[] = {
    {"commitsave", commitsave, METH_NOARGS, NULL},
    {"startboost", startboost, METH_NOARGS, NULL},
    {"disableboost", disableboost, METH_NOARGS, NULL},
    {"restartprogram", restartprogram, METH_NOARGS, NULL},
    { "mem_info", py_mem_info, METH_NOARGS, "Print memory status to log" },
    {NULL, NULL, 0, NULL}
};

static struct PyModuleDef otrh_module = {
    PyModuleDef_HEAD_INIT,
    "_otrhlibnx",
    NULL,
    -1,
    OtrhMethods
};

PyMODINIT_FUNC PyInit__otrhlibnx(void)
{
    return PyModule_Create(&otrh_module);
}


/* Init functions of the statically linked Cython modules. renpy_static_modules.h is
   generated by make_static_modules.py from renpy-source/src/Setup (the module list
   Ren'Py's setup.py writes), as X(dotted name, init function) entries; each module's
   PyInit_<leaf> is renamed PyInit_<package>_<leaf> there so leaves can't collide.
   Expanding it here and in the inittab below keeps both in step with what was built. */
#include "renpy_static_modules.h"

#define X(name, fn) PyMODINIT_FUNC fn(void);
RENPY_STATIC_MODULES(X)
#undef X


/* -------------------------------------------------------
   Heap override
------------------------------------------------------- */

/* Deliberately NOT named __libnx_initheap, so libnx uses its default heap init.
   The custom override (svcGetInfo/svcSetHeapSize with a hand-computed size) runs
   before any logging exists and hung on real hardware while working under Ryujinx.
   Rename back to __libnx_initheap to re-enable the custom heap sizing. */
void renpyswitch_initheap_unused(void)
{
    void* addr = NULL;
    u64 size = 0;
    u64 mem_available = 0, mem_used = 0;

    svcGetInfo(&mem_available, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&mem_used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);

    // ИЗМЕНЕНИЕ: Оставляем системе 64МБ (0x4000000) вместо 2МБ.
    // Это даст буфер для работы файловой системы при сохранении.
    if (mem_available > mem_used + 0x4000000)
        size = (mem_available - mem_used - 0x4000000) & ~0x1FFFFF;

    if (size == 0)
        size = 0x2000000*16; // 256 MB fallback

    Result rc = svcSetHeapSize(&addr, size);
    if (R_FAILED(rc) || addr == NULL)
        diagAbortWithResult(MAKERESULT(Module_Libnx, LibnxError_HeapAllocFailed));

    extern char* fake_heap_start;
    extern char* fake_heap_end;

    fake_heap_start = (char*)addr;
    fake_heap_end   = (char*)addr + size;
}

/* -------------------------------------------------------
   Save creation
------------------------------------------------------- */

Result createSaveData(void)
{
    FsSaveDataAttribute attr = {0};
    FsSaveDataCreationInfo crt = {0};
    FsSaveDataMetaInfo meta = {0};

    attr.application_id = cur_progid;
    attr.uid = userID;
    attr.save_data_type = FsSaveDataType_Account;

    crt.save_data_size = 0x800000;   // 8 MB
    crt.journal_size   = 0x400000;   // 4 MB
    crt.available_size = 0x8000;
    crt.save_data_space_id = FsSaveDataSpaceId_User;

    return fsCreateSaveDataFileSystem(&attr, &crt, &meta);
}

/* -------------------------------------------------------
   App init / exit
------------------------------------------------------- */

void userAppInit()
{
    nsInitialize();
    /* fs, sdmc, and the wall-clock time service (timeInitialize + __libnx_init_time)
       are already brought up by libnx's default __appInit() before this hook runs, so
       we don't repeat them. The clock matters for saves: without it time() returns
       epoch 0 and files are stamped 1970. */

    freopen("sdmc:/renpy_switch.log", "a", stdout);
    /* Don't freopen the SAME file twice — opening renpy_switch.log a second time
       for append fails on the Switch FS, leaving fd 2 (stderr) dangling and
       swallowing every Python traceback. Point stderr at stdout's handle (2>&1). */
    dup2(fileno(stdout), fileno(stderr));

    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    printf("=== Ren'Py 8 Switch launcher ===\n"); fflush(stdout);

    Result rc = 0;
    PselUserSelectionSettings settings;
    
    rc = svcGetInfo(&cur_progid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    rc = accountInitialize(AccountServiceType_Application);
    rc = accountGetPreselectedUser(&userID);
    
    if (R_FAILED(rc)) {
        s32 count;
        accountGetUserCount(&count);

        if (count > 1) {
            // Показываем селектор пользователей
            rc = pselShowUserSelector(&userID, &settings);
            
            // Если пользователь нажал отмену, завершаем программу
            if (R_FAILED(rc) || !accountUidIsValid(&userID)) {
                printf("User selection cancelled. Exiting...\n");
                fflush(stdout);
                
                // Даем время для записи лога
                svcSleepThread(2000000000ULL); // 2 секунды
                
                // Завершаем программу
                exit(0);
            }
        } else if (count == 1) {
            s32 loadedUsers;
            AccountUid account_ids[1];
            accountListAllUsers(account_ids, 1, &loadedUsers);
            if (count > 0) {
                userID = account_ids[0];
            }
        } else {
            // Нет пользователей - завершаем программу
            printf("No users found. Exiting...\n");
            fflush(stdout);
            svcSleepThread(2000000000ULL);
            exit(0);
        }
    }

    // Дополнительная проверка после всех операций
    if (!accountUidIsValid(&userID)) {
        printf("Invalid user selected. Exiting...\n");
        fflush(stdout);
        svcSleepThread(2000000000ULL);
        exit(0);
    }

    // Если пользователь выбран, продолжаем инициализацию
    rc = fsdevMountSaveData("save", cur_progid, userID);
    if (R_FAILED(rc)) {
        rc = createSaveData();
        rc = fsdevMountSaveData("save", cur_progid, userID);
    }

    romfsInit();
    socketInitializeDefault();

    /* If launched via `nxlink`, redirect stdout/stderr to the nxlink host so we get
       real-time console output over the network. Returns -1 when not launched via
       nxlink, in which case the sdmc:/renpy_switch.log redirect above stays active. */
    nxlinkStdio();
}

void userAppExit(void)
{
    /* This is only a HOOK. libnx's default __appExit() (runtime/init.c) calls us
       first and then tears down the standard services ITSELF:
           fsdevUnmountAll(); fsExit(); timeExit(); hidExit(); appletExit(); smExit();
       So we must NOT repeat any of that (doing so double-freed and faulted before).
       We close ONLY what WE opened in userAppInit() that libnx does not.

       This matters more than it looks: hbloader loads our NRO inside its own
       long-lived process and, on exit, we return to it (hbmenu) rather than ending
       the process — so any service session we leave open persists, and the NEXT
       launch collides with it. That was the "reload crashes the console" bug: we
       leaked the bsd socket session, so run 2's socketInitializeDefault() aborted the
       bsdsocket sysmodule (User Break) and took hbloader down. So we MUST:
         - appletUnlockExit(): balance the startup appletLockExit().
         - fsdevCommitDevice("save"): flush saves to NAND before libnx unmounts.
         - socketExit(): release the bsd session (the reload-crash fix). It only
           appeared to hang before because worker threads were still alive — SDL_Quit()
           and stopping the scan threads now join them before we reach here.
         - accountExit() / nsExit(): release the account + ns sessions we opened.
       romfs is unmounted by libnx's fsdevUnmountAll(). */
    switch_live2d_exit();
    appletUnlockExit();

    if (fsdevGetDeviceFileSystem("save"))
        fsdevCommitDevice("save");

    socketExit();
    accountExit();
    nsExit();
}

/* -------------------------------------------------------
   Error helper
------------------------------------------------------- */

void show_error(const char* message)
{
    printf("[main] show_error: %s\n", message); fflush(stdout);
    PyErr_Print();

    ErrorSystemConfig c;
    errorSystemCreate(&c, message, message);
    errorSystemShow(&c);

    Py_Exit(1);
}

static AppletHookCookie applet_hook_cookie;
static void on_applet_hook(AppletHookType hook, void *param)
{
   switch (hook)
   {
      case AppletHookType_OnExitRequest:
        fsdevCommitDevice("save");
        svcSleepThread(1500000000ULL);
        appletUnlockExit();
        break;

      default:
         break;
   }
}

/* -------------------------------------------------------
   Boot splash
------------------------------------------------------- */

/* Draw a splash via the SDL_Renderer path (works on hardware, unlike Ren'Py's
   software-surface presplash). We present the image and LEAVE the window up: the
   Switch keeps showing the last presented frame during the ~5-8s Python/Ren'Py
   init (which renders nothing), and Ren'Py's first frame later replaces it.
   No-op if romfs:/Contents/splash.png is absent. */
static void show_splash(void)
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        printf("[splash] SDL video init failed: %s\n", SDL_GetError()); fflush(stdout);
        return;
    }

    SDL_Window *win = SDL_CreateWindow("Splash", 1920, 1080,
        SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN);
    if (!win) { printf("[splash] window failed: %s\n", SDL_GetError()); fflush(stdout); return; }

    SDL_Renderer *ren = SDL_CreateRenderer(win, NULL);
    if (!ren) { printf("[splash] renderer failed: %s\n", SDL_GetError()); fflush(stdout); SDL_DestroyWindow(win); return; }

    SDL_Texture *tex = IMG_LoadTexture(ren, "romfs:/Contents/splash.png");
    if (!tex) {
        printf("[splash] no splash.png (%s); skipping\n", SDL_GetError()); fflush(stdout);
        SDL_DestroyRenderer(ren); SDL_DestroyWindow(win);
        return;
    }

    int sw = 0, sh = 0;
    SDL_GetCurrentRenderOutputSize(ren, &sw, &sh);
    SDL_FRect dst = {0, 0, (float)sw, (float)sh};
    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderTexture(ren, tex, NULL, &dst);
    SDL_RenderPresent(ren);
    SDL_DestroyTexture(tex);
    printf("[splash] shown (%dx%d); window left for Ren'Py to adopt\n", sw, sh); fflush(stdout);

    /* Leave the window + GL context current (do NOT destroy ren/win or quit video)
       and tell Ren'Py's display.pyx to adopt THIS window instead of creating a
       second one on the single nwindow. The presented splash persists on the
       framebuffer through init until Ren'Py's first frame draws over it. */
    setenv("RENPY_ADOPT_GL_WINDOW", "1", 1);
    (void)win; (void)ren;
}

/* -------------------------------------------------------
   Main
------------------------------------------------------- */

int main(int argc, char* argv[])
{
   	// Проверяем, что пользователь выбран
    if (!accountUidIsValid(&userID)) {
        printf("No user selected. Game cannot start.\n");
        fflush(stdout);
        svcSleepThread(2000000000ULL); // Даем время для записи в лог
        return 0;
    }

    /* Loader build: skip the intro video + logo splash. There's no embedded game
       (so no game/intro.webm) and no logo assets, so these only no-op — and each
       does a full SDL/Mesa init+teardown cycle. Dropping them keeps the GPU cycles
       to picker -> Ren'Py (one re-init, the known-good pattern) and speeds up boot.
       (Re-enable for an embedded-game build that ships an intro/logos.) */
    /* video_player_init(); play_video_file_delay("romfs:/Contents/game/intro.webm", 1, 3.0f); video_player_quit(); */
    /* show_logos(); */
    /* video_player_init(); play_video_file_delay("romfs:/Contents/game/intro.webm", 1, 3.0f); video_player_quit(); */

    /* Boot splash disabled: the leave-window adoption faults on hardware because SDL
       forbids mixing an SDL_Renderer with a separate GL context on one window. To do
       this cleanly main.c must create a *raw GL* context (no SDL_Renderer) and Ren'Py
       must adopt that same context. Until then, keep the known-good boot. */
    /* show_splash(); */

    printf("[main] video/logos done; configuring Python\n"); fflush(stdout);
    log_image_support();
    // printf("=== Testing video playback ===\n");
    
    // // Инициализируем видео-плеер
    // video_player_init();
    
    // // 1. Из корня romfs
    // printf("\n=== Test: romfs:/intro.mp4 ===\n");
    // play_video_file_delay("romfs:/intro.mp4", 1, 3.0f);
    
    // // 2. Из папки Contents в romfs
    // printf("\n=== Test: romfs:/Contents/intro.mp4 ===\n");
    // play_video_file_delay("romfs:/Contents/intro.mp4", 1, 1.0f);
    
    // // 3. Из папки game/video в romfs
    // printf("\n=== Test: romfs:/Contents/game/video/intro.mp4 ===\n");
    // play_video_file_delay("romfs:/Contents/game/video/intro.mp4", 1, 1.0f);
    
    // // 4. Относительный путь (будет автоматически разрешен)
    // printf("\n=== Test: intro.mp4 ===\n");
    // play_video_file_delay("intro.mp4", 1, 1.0f);
    
    // // 5. С SD карты
    // printf("\n=== Test: sdmc:/intro.mp4 ===\n");
    // play_video_file_delay("sdmc:/intro.mp4", 1, 1.0f);
    
    // // Деинициализируем видео-плеер
    // video_player_quit();
   
    chdir("romfs:/Contents");
    setlocale(LC_ALL, "C");
    setenv("MESA_NO_ERROR", "1", 1);
    /* Force double-buffering. The Switch BufferQueue here only allows 1 acquired
       buffer (2-slot/double-buffered), but Mesa defaults to triple-buffering and
       tries to keep 2 in flight -> "max acquired buffer count: 2 (max: 1)" and a
       swap deadlock after a few frames. Pin double-buffering to match the queue. */
    setenv("SDL_VIDEO_DOUBLE_BUFFER", "1", 1);
    /* Disable vsync. The GL swap was blocking on a vblank/fence event that never
       returns on the Switch (menu freezes ~1-2s, then the GPU wait times out and
       Ryujinx closes). Without vsync, eglSwapBuffers does not wait on vblank. */
    setenv("vblank_mode", "0", 1);
    setenv("RENPY_GL_VSYNC", "0", 1);

    /* This is the Ren'Py LOADER: it shows NO picker of its own. The game to run is
       chosen by the external game picker, which chains here via envSetNextLoad and
       passes the selection ON THE COMMAND LINE. Environment variables set with
       setenv() do NOT survive the NRO hand-off, so — exactly like the Godot runtime
       is booted with `--main-pack "<pck>"` — the picker invokes us as:

           renpy_loader.nro --archive "sdmc:/renpy/MyGame.zip" --kind zip --root "MyGame/game/"

       We translate those args into the RENPY_SWITCH_GAME_* env vars that
       renpy.loader.find_switch_archive() reads in THIS process (where setenv works). */
    int have_archive = 0;
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--archive") == 0) {
            setenv("RENPY_SWITCH_GAME_ARCHIVE", argv[++i], 1);
            have_archive = 1;
        } else if (strcmp(argv[i], "--kind") == 0) {
            setenv("RENPY_SWITCH_GAME_KIND", argv[++i], 1);
        } else if (strcmp(argv[i], "--root") == 0) {
            setenv("RENPY_SWITCH_GAME_ROOT", argv[++i], 1);
        }
    }
    for (int i = 0; i < argc; i++) { printf("[loader] argv[%d]=%s\n", i, argv[i]); }
    fflush(stdout);

    /* Fallback for a manual/direct hbmenu launch with no args: a hand-written
       sdmc:/renpy/game.txt naming the archive (path / kind / root, one per line). */
    if (!have_archive) {
        FILE *sel = fopen("sdmc:/renpy/game.txt", "r");
        if (sel) {
            static const char *keys[3] = {
                "RENPY_SWITCH_GAME_ARCHIVE", "RENPY_SWITCH_GAME_KIND", "RENPY_SWITCH_GAME_ROOT" };
            char line[600];
            for (int i = 0; i < 3 && fgets(line, sizeof line, sel); i++) {
                line[strcspn(line, "\r\n")] = '\0';
                if (line[0]) {
                    setenv(keys[i], line, 1);
                    printf("[switch] %s=%s\n", keys[i], line);
                }
            }
            fclose(sel);
            fflush(stdout);
        }
    }

    appletLockExit();
    appletHook(&applet_hook_cookie, on_applet_hook, NULL);

    /* The legacy Py_* global flags (Py_NoSiteFlag, Py_OptimizeFlag, ...) were removed
       here: they're deprecated since 3.12 (slated for removal) and redundant — the
       PyConfig fields set below are their exact equivalents (site_import,
       use_environment, user_site_directory, write_bytecode, optimization_level). */
    PyConfig config;

    PyConfig_InitPythonConfig(&config);

     /* ---- Указываем Python'у его местоположение ---- */
    /* Это устранит ошибку "Could not find platform independent libraries" */
    PyStatus status;
    
    status = PyConfig_SetString(&config, &config.home, L"romfs:/Contents");
    if (PyStatus_Exception(status)) goto exception;

    status = PyConfig_SetString(&config, &config.prefix, L"romfs:/Contents");
    if (PyStatus_Exception(status)) goto exception;
    
    status = PyConfig_SetString(&config, &config.exec_prefix, L"romfs:/Contents");
    if (PyStatus_Exception(status)) goto exception;
   
    /* Give the import system the stdlib (inside lib.zip) + Ren'Py BEFORE init, and
       tell Python to use exactly these paths instead of computing from prefix/home.
       Without this, Py_InitializeFromConfig can't import 'encodings' and aborts. */
    config.module_search_paths_set = 1;
    PyWideStringList_Append(&config.module_search_paths, L"romfs:/Contents/lib.zip");
    PyWideStringList_Append(&config.module_search_paths, L"romfs:/Contents");
    PyWideStringList_Append(&config.module_search_paths, L"romfs:/Contents/renpy/common");
   
    /* ---- Critical for Python 3.9 embedded ---- */
    /* Switch has no /dev/urandom and newlib's entropy call fails, which makes
       _Py_HashRandomization_Init abort. Pin a fixed hash seed (0 = randomization
       off) so init never asks the OS for entropy. */
    config.use_hash_seed = 1;
    config.hash_seed = 0;
    /* Unbuffered Python stdio so tracebacks reach the log before we exit. */
    config.buffered_stdio = 0;
    config.isolated = 0;
    config.use_environment = 0;
    config.site_import = 0;
    config.user_site_directory = 0;
    config.write_bytecode = 0;
    config.optimization_level = 2;
    config.verbose = 0;

    /* Filesystem encoding */
    status = PyConfig_SetString(&config,
                                &config.filesystem_encoding,
                                L"utf-8");
    if (PyStatus_Exception(status)) goto exception;

    status = PyConfig_SetString(&config,
                                &config.filesystem_errors,
                                L"surrogateescape");
    if (PyStatus_Exception(status)) goto exception;

    /* ---- stdlib: ONLY lib.zip ---- */
    config.module_search_paths_set = 1;

    status = PyWideStringList_Append(
        &config.module_search_paths,
        L"romfs:/Contents/lib.zip"
    );
    if (PyStatus_Exception(status)) goto exception;

    /* ---- argv ---- */
    wchar_t* pyargv[] = {
        L"romfs:/Contents/renpy.py",
        NULL
    };
    status = PyConfig_SetArgv(&config, 1, pyargv);
    if (PyStatus_Exception(status)) goto exception;

   
    /* Replaces the deprecated Py_SetProgramName(); set it on the config instead. */
    status = PyConfig_SetString(&config, &config.program_name, L"RenPy8.6.2");
    if (PyStatus_Exception(status)) goto exception;



    /* ---- Builtin modules ---- */
    static struct _inittab builtins[] = {

       //{"pygame_sdl2", PyInit_pygame_sdl2},

        {"_nx", PyInit__nx},
        {"_otrhlibnx", PyInit__otrhlibnx},
        {"_switch_splash", PyInit__switch_splash},

        /* Ren'Py's Cython modules (see renpy_static_modules.h above). */
#define X(name, fn) {name, fn},
        RENPY_STATIC_MODULES(X)
#undef X

        {NULL, NULL}
    };

    /* ---- Sanity check ---- */
    FILE* libzip = fopen("romfs:/Contents/lib.zip", "rb");
    if (!libzip) {
        show_error("Could not find lib.zip");
    }
    fclose(libzip);

    FILE* renpy_file = fopen("romfs:/Contents/renpy.py", "rb");
    if (!renpy_file) {
        show_error("Could not find renpy.py");
    }   

    printf("[main] registering builtins + initializing Python\n"); fflush(stdout);
    PyImport_ExtendInittab(builtins);

    /* ---- Initialize Python ---- */
    printf("[main] calling Py_InitializeFromConfig\n"); fflush(stdout);
    status = Py_InitializeFromConfig(&config);
    if (PyStatus_Exception(status)) {
        printf("[main] Py_InitializeFromConfig FAILED: func=%s err_msg=%s\n",
               status.func ? status.func : "(null)",
               status.err_msg ? status.err_msg : "(null)");
        fflush(stdout);
        goto exception;
    }
    PyConfig_Clear(&config);
    printf("[main] Python initialized OK\n"); fflush(stdout);


    /* pygame_sdl2 is merged into renpy.pygame (since 8.5); renpy.py imports what it needs. */


    int python_result;
    python_result = PyRun_SimpleString(
    "import sys, os\n"
    "sys.path.insert(0, 'romfs:/Contents/lib.zip')\n"
    /* Log the real platform string CPython was built with, before we override it. */
    "os.write(1, ('[main] sys.platform (real) = %r\\n' % (sys.platform,)).encode('utf-8','replace'))\n"
    /* PyNX's CPython doesn't report platform 'horizon', but the whole Switch port
       keys off `sys.platform == 'horizon'` (renpy/__init__.py sets renpy.switch from
       it). Force it here so every Switch conditional fires as designed. */
    "sys.platform = 'horizon'\n"
    "os.write(1, ('[main] sys.platform (now)  = %r\\n' % (sys.platform,)).encode('utf-8','replace'))\n"
    );
    
    if (python_result == -1)
    {
        show_error("Could not set the Python path.\n\nThis is an internal error and should not occur during normal usage.");
    }
   #define x(lib) \
    { \
        if (PyRun_SimpleString("import " lib) == -1) \
        { \
            show_error("Could not import python library " lib ".\n\nPlease ensure that you have extracted the files correctly so that the \"lib\" folder is in the same directory as the nsp file, and that the \"lib\" folder contains the folder \"python3.9\". \nInside that folder, the file \"" lib ".py\" or folder \"" lib "\" needs to exist."); \
        } \
    }

    x("os");
    x("encodings");

    #undef x

    /* ---- Run Ren'Py ---- */
    printf("[main] running renpy.py ...\n"); fflush(stdout);

    /* Run renpy.py in the __main__ namespace so `__name__ == "__main__"` and
       `sys.modules["__main__"]` resolve correctly for Ren'Py's bootstrap. We use
       PyRun_FileEx (not the *Simple* variant) so that on error the exception stays
       SET instead of being auto-printed to sys.stderr — which Ren'Py swaps around.
       We then dump the formatted traceback straight to fd 2 (our log) via os.write,
       which no sys.stderr reassignment can hide. */
    int rc = 0;
    int clean_exit = 0;
    {
        PyObject *main_mod  = PyImport_AddModule("__main__");   /* borrowed */
        PyObject *main_dict = PyModule_GetDict(main_mod);       /* borrowed */
        /* Normal script execution sets __file__; PyRun_FileEx does not, and
           renpy.py references it on non-horizon paths. Set it defensively. */
        {
            PyObject *fn = PyUnicode_FromString("romfs:/Contents/renpy.py");
            PyDict_SetItemString(main_dict, "__file__", fn);
            Py_DECREF(fn);
        }
        PyObject *res = PyRun_FileEx(renpy_file, "romfs:/Contents/renpy.py",
                                     Py_file_input, main_dict, main_dict, 1 /*closeit*/);
        if (res == NULL) {
            PyObject *exc = PyErr_GetRaisedException();         /* steals ref, clears error */

            if (exc && PyErr_GivenExceptionMatches(exc, PyExc_SystemExit)) {
                /* NOT a crash. Ren'Py's Quit action (and config.quit) calls sys.exit(),
                   which reaches us as SystemExit — the same NULL return a real error
                   gives. Treat it as a normal shutdown: don't pop the Switch error
                   applet (show_error), just fall through and return to hbmenu. */
                clean_exit = 1;
                printf("[main] Ren'Py exited normally (SystemExit)\n"); fflush(stdout);
                Py_XDECREF(exc);
            } else {
                rc = -1;
                PyDict_SetItemString(main_dict, "_renpy_exc", exc ? exc : Py_None);
                PyRun_SimpleString(
                    "import os, traceback\n"
                    "try:\n"
                    "    _t = ''.join(traceback.format_exception(_renpy_exc))\n"
                    "except BaseException as _e:\n"
                    "    _t = '[py] could not format exception: %r\\n' % (_e,)\n"
                    "os.write(2, b'[py] === renpy.py traceback ===\\n')\n"
                    "os.write(2, _t.encode('utf-8', 'replace'))\n"
                    "os.write(2, b'[py] === end traceback ===\\n')\n"
                );
                Py_XDECREF(exc);
            }
        } else {
            Py_DECREF(res);
        }
    }
    printf("[main] renpy.py returned %d (clean_exit=%d)\n", rc, clean_exit); fflush(stdout);

    if (clean_exit) {
        /* Exit is mode-aware, because applet mode and application mode need opposite
           handling — and the mode is fixed by HOW hbloader was launched:

           - APPLICATION mode (forwarder NSP / title takeover; AppletType_*Application):
             full memory, and svcExitProcess() is the normal, clean exit to HOME with
             NO error dialog. Each launch is then a fresh process, so relaunch works and
             Mesa re-inits from scratch. This is the recommended way to run the loader.

           - APPLET mode (launched via the album applet; AppletType_LibraryApplet):
             svcExitProcess() there pops the system "closed because an error occurred"
             notice, so instead we return to hbloader (hbmenu) cleanly. Caveat: applet
             mode reuses this process on relaunch, and Mesa/nouveau does not re-init a
             second time in one process (run 2's first GPU alloc faults). So relaunch is
             only reliable in application mode. */
        appletUnlockExit();
        if (fsdevGetDeviceFileSystem("save"))
            fsdevCommitDevice("save");
        fflush(stdout);

        AppletType at = appletGetAppletType();
        if (at == AppletType_Application || at == AppletType_SystemApplication) {
            printf("[main] clean exit (application mode) -> svcExitProcess -> HOME\n"); fflush(stdout);
            svcExitProcess();
        }

        /* Applet mode: clean return to hbmenu, no dialog. Free the GPU while Mesa/EGL
           is still alive (order matters — eglTerminate AFTER SDL_Quit crashed with
           PC=1 via a freed dispatch pointer), then SDL_Quit() to join SDL's threads,
           then _exit() to skip the faulting static-destructor pass. */
        printf("[main] clean exit (applet mode) -> eglTerminate + SDL_Quit + _exit\n"); fflush(stdout);
        {
            EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
            if (dpy != EGL_NO_DISPLAY) {
                eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
                eglTerminate(dpy);
            }
            eglReleaseThread();
        }
        SDL_Quit();
        _exit(0);
    }

    if (rc != 0) {
        show_error("Ren'Py execution failed");
    }

    Py_Finalize();
    return 0;

exception:
    PyConfig_Clear(&config);
    if (PyStatus_IsExit(status)) {
        return status.exitcode;
    }
    show_error(status.err_msg);
    Py_ExitStatusException(status);
}
