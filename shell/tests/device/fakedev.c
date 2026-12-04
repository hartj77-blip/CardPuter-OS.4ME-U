// LD_PRELOAD shim: lets the device build of ZeroShell run on a PC with no
// framebuffer and no keyboard. A plain file stands in for the LCD
// (ZS_FRAMEBUFFER) and a FIFO for the keyboard (ZS_KEYBOARD); this answers
// the few ioctls those would not. Used by device_test.py.
//
// With ZS_FAKE_TTY=<file>, stdin is a console too (console_test.py): the file
// holds its screen mode and keyboard mode, as "<KD_TEXT|KD_GRAPHICS> <K_...>",
// which the test reads and rewrites.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/tiocl.h>
#include <linux/vt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>

#define W 320
#define H 170

static const char* fake_tty(void) {
    const char* f = getenv("ZS_FAKE_TTY");
    return f && *f ? f : NULL;
}

static void tty_read(int* mode, int* kb) {
    *mode = KD_TEXT;
    *kb = K_UNICODE;
    FILE* f = fopen(fake_tty(), "r");
    if (!f) return;
    if (fscanf(f, "%d %d", mode, kb) != 2) { *mode = KD_TEXT; *kb = K_UNICODE; }
    fclose(f);
}

static void tty_write(int mode, int kb) {
    FILE* f = fopen(fake_tty(), "w");
    if (!f) return;
    fprintf(f, "%d %d\n", mode, kb);
    fclose(f);
}

int isatty(int fd) {
    static int (*real)(int);
    if (!real) real = dlsym(RTLD_NEXT, "isatty");
    if (fd == 0 && fake_tty()) return 1;
    return real(fd);
}

int ioctl(int fd, unsigned long req, ...) {
    static int (*real)(int, unsigned long, void*);
    if (!real) real = dlsym(RTLD_NEXT, "ioctl");
    va_list ap;
    va_start(ap, req);
    void* arg = va_arg(ap, void*);
    va_end(ap);
    int r = real(fd, req, arg);
    if (r == 0 || (errno != ENOTTY && errno != EINVAL)) return r;
    if (fd == 0 && fake_tty()) {
        int mode, kb;
        tty_read(&mode, &kb);
        if (req == KDGETMODE) { *(int*)arg = mode; return 0; }
        if (req == KDGKBMODE) { *(int*)arg = kb; return 0; }
        if (req == KDSETMODE) { tty_write((int)(long)arg, kb); return 0; }
        if (req == KDSKBMODE) { tty_write(mode, (int)(long)arg); return 0; }
        if (req == TIOCLINUX) return 0;
    }
    if (req == FBIOGET_VSCREENINFO) {
        struct fb_var_screeninfo* v = arg;
        memset(v, 0, sizeof *v);
        v->xres = v->xres_virtual = W;
        v->yres = v->yres_virtual = H;
        v->bits_per_pixel = 16;
        v->red.offset = 11; v->red.length = 5;
        v->green.offset = 5; v->green.length = 6;
        v->blue.offset = 0; v->blue.length = 5;
        return 0;
    }
    if (req == FBIOGET_FSCREENINFO) {
        struct fb_fix_screeninfo* f = arg;
        memset(f, 0, sizeof *f);
        f->line_length = W * 2;
        f->smem_len = W * H * 2;
        return 0;
    }
    if (req == FBIOPUT_VSCREENINFO || req == FBIOBLANK) return 0;
    if (_IOC_TYPE(req) == 'E' && _IOC_NR(req) == _IOC_NR(EVIOCGNAME(0))) {
        const char name[] = "tca8418c";   // M5's driver names the device after its I2C client
        size_t n = _IOC_SIZE(req) < sizeof name ? _IOC_SIZE(req) : sizeof name;
        memcpy(arg, name, n);
        return (int)n;
    }
    errno = ENOTTY;
    return -1;
}
