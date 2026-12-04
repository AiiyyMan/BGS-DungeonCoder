/* CardputerZero / Raspberry Pi backend: draws straight to the Linux
 * framebuffer and reads the keyboard through evdev. No libraries needed.
 *   DUNGEONCODER_FB   framebuffer device (default: the LCD, found the same way
 *                the stock launcher finds it)
 *   DUNGEONCODER_KBD  keyboard event device (default: every keyboard found)
 *   DUNGEONCODER_SPEAKER  ALSA playback device (default: try "default", then
 *                the first four sound cards)
 *
 * Sound is played by running aplay (part of alsa-utils, which the stock
 * system has) and sending it samples down a pipe.
 *
 * When started from the stock launcher's app list, the launcher stops
 * drawing and hands us the screen, but keeps listening for a long press of
 * Esc so it can close a stuck app. So in that case we must not grab the
 * keyboard for ourselves. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "gfx.h"
#include "plat.h"
#include "sound.h"

#define MAX_KBD 8

static int fb_fd = -1, tty_fd = -1;
static uint8_t *fb_mem;
static size_t fb_len;
static struct fb_var_screeninfo vi;
static struct fb_fix_screeninfo fi;
static int scale = 1, off_x, off_y;
static int kbd[MAX_KBD], n_kbd;
static volatile sig_atomic_t got_signal;
static struct timespec next_frame;
static uint32_t lut[65536]; /* our RGB565 -> the screen's pixel format */
static int native565;
static char info[80];
static int from_launcher;

/* The LCD is not always fb0 (HDMI can take that number). */
static const char *find_lcd(void)
{
    static char path[64];
    const char *e;
    FILE *f;

    if ((e = getenv("DUNGEONCODER_FB")) && *e)
        return e;
    if ((e = getenv("APPLAUNCH_LINUX_FBDEV_DEVICE")) && *e)
        return e; /* set by the launcher for the apps it starts */
    if (access("/dev/fb_lcd", F_OK) == 0)
        return "/dev/fb_lcd";
    f = fopen("/proc/fb", "r");
    if (f) {
        char line[128];
        int n;
        while (fgets(line, sizeof line, f)) {
            if (strstr(line, "st7789") && sscanf(line, "%d", &n) == 1) {
                fclose(f);
                snprintf(path, sizeof path, "/dev/fb%d", n);
                return path;
            }
        }
        fclose(f);
    }
    return "/dev/fb0";
}

static uint32_t field(unsigned v8, const struct fb_bitfield *f)
{
    if (!f->length)
        return 0;
    return (uint32_t)(f->length >= 8 ? v8 << (f->length - 8)
                                     : v8 >> (8 - f->length))
           << f->offset;
}

static void build_lut(void)
{
    native565 = vi.bits_per_pixel == 16 && vi.red.offset == 11 &&
                vi.red.length == 5 && vi.green.offset == 5 &&
                vi.green.length == 6 && vi.blue.offset == 0 &&
                vi.blue.length == 5;
    for (unsigned p = 0; p < 65536; p++) {
        unsigned r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
        r = (r << 3) | (r >> 2);
        g = (g << 2) | (g >> 4);
        b = (b << 3) | (b >> 2);
        lut[p] = field(r, &vi.red) | field(g, &vi.green) |
                 field(b, &vi.blue) | field(255, &vi.transp);
    }
    snprintf(info, sizeof info, "%uX%u %uBPP R%u/%u G%u/%u B%u/%u A%u/%u",
             vi.xres, vi.yres, vi.bits_per_pixel, vi.red.offset,
             vi.red.length, vi.green.offset, vi.green.length, vi.blue.offset,
             vi.blue.length, vi.transp.offset, vi.transp.length);
}

const char *plat_info(void) { return info; }

static void on_signal(int sig)
{
    (void)sig;
    got_signal = 1;
}

static int test_bit(const unsigned long *bits, int bit)
{
    return (bits[bit / (8 * sizeof(long))] >> (bit % (8 * sizeof(long)))) & 1;
}

static void add_keyboard(const char *path)
{
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1];
    int fd;

    if (n_kbd >= MAX_KBD)
        return;
    fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return;
    memset(keys, 0, sizeof keys);
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0 ||
        !test_bit(keys, KEY_A) || !test_bit(keys, KEY_ENTER)) {
        close(fd);
        return;
    }
    if (!from_launcher)
        ioctl(fd, EVIOCGRAB, 1); /* keep key presses out of the terminal */
    kbd[n_kbd++] = fd;
}

static void find_keyboards(void)
{
    const char *one = getenv("DUNGEONCODER_KBD");
    DIR *d;
    struct dirent *e;

    if (one) {
        add_keyboard(one);
        return;
    }
    d = opendir("/dev/input");
    if (!d)
        return;
    while ((e = readdir(d)) != NULL) {
        char path[300];
        if (strncmp(e->d_name, "event", 5))
            continue;
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        add_keyboard(path);
    }
    closedir(d);
}

/* ---- speaker ---- */

#define SPK_LOG "/tmp/dungeoncoder-sound.log"
#define SPK_LEAD (SND_RATE * 5 / 100) /* keep this much sound ahead of now */
#define N_SPK_DEVS 5

static const char *spk_devs[N_SPK_DEVS] = { "default", "plughw:0,0", "plughw:1,0",
                                            "plughw:2,0", "plughw:3,0" };
static int spk_fd = -1, spk_try;
static pid_t spk_pid;
static struct timespec spk_t0;
static long long spk_sent; /* samples handed over since spk_t0 */

static void spk_stop(void)
{
    if (spk_fd >= 0)
        close(spk_fd);
    spk_fd = -1;
    if (spk_pid > 0) {
        kill(spk_pid, SIGTERM);
        waitpid(spk_pid, NULL, 0);
    }
    spk_pid = 0;
}

/* Start aplay on the next device worth trying. A device that does not work
 * makes aplay exit at once, which spk_pump sees as the pipe closing, and
 * then it comes back here for the one after. With none left the game is
 * simply silent. */
static void spk_next(void)
{
    spk_stop();
    while (spk_try < N_SPK_DEVS) {
        const char *dev = spk_devs[spk_try++];
        int p[2];

        if (!dev || !*dev || pipe(p) < 0)
            continue;
        spk_pid = fork();
        if (spk_pid == 0) {
            int log = open(SPK_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            dup2(p[0], 0);
            if (log >= 0) {
                dup2(log, 1);
                dup2(log, 2);
            }
            for (int fd = 3; fd < 256; fd++)
                close(fd);
            execlp("aplay", "aplay", "-q", "-D", dev, "-f", "S16_LE", "-r",
                   "22050", "-c", "1", "-t", "raw", "-B", "60000", (char *)NULL);
            _exit(127);
        }
        close(p[0]);
        if (spk_pid < 0) {
            close(p[1]);
            spk_pid = 0;
            continue;
        }
        spk_fd = p[1];
        fcntl(spk_fd, F_SETFL, O_NONBLOCK);
        fcntl(spk_fd, F_SETPIPE_SZ, 4096); /* a small pipe: no long delay */
        clock_gettime(CLOCK_MONOTONIC, &spk_t0);
        spk_sent = 0;
        return;
    }
}

/* Once a frame: mix as much sound as time has passed and hand it to aplay.
 * If aplay cannot take it all, the rest is dropped, never queued, so sound
 * stays in step with the picture. */
static void spk_pump(void)
{
    static int16_t buf[SND_RATE / 4];
    struct timespec now;
    long long due;
    int n;
    ssize_t put;

    if (spk_fd < 0)
        return;
    clock_gettime(CLOCK_MONOTONIC, &now);
    due = (long long)(now.tv_sec - spk_t0.tv_sec) * SND_RATE +
          (long long)(now.tv_nsec - spk_t0.tv_nsec) * SND_RATE / 1000000000LL +
          SPK_LEAD - spk_sent;
    if (due <= 0)
        return;
    if (due > SND_RATE / 4) { /* we stalled: start again from now */
        spk_sent += due - SPK_LEAD;
        due = SPK_LEAD;
    }
    n = (int)due;
    snd_mix(buf, n);
    spk_sent += n;
    put = write(spk_fd, buf, (size_t)n * sizeof buf[0]);
    if (put < 0 && errno == EPIPE)
        spk_next(); /* aplay has gone */
    else if (put > 0 && (put & 1))
        (void)!write(spk_fd, "", 1); /* keep samples whole */
}

int plat_init(void)
{
    const char *dev = find_lcd();
    const char *launcher = getenv("APPLAUNCH_LINUX_FBDEV_DEVICE");
    struct sigaction sa;

    from_launcher = launcher && *launcher;
    fb_fd = open(dev, O_RDWR);
    if (fb_fd < 0) {
        perror(dev);
        return -1;
    }
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vi) < 0 ||
        ioctl(fb_fd, FBIOGET_FSCREENINFO, &fi) < 0) {
        perror("framebuffer info");
        return -1;
    }
    if (vi.bits_per_pixel != 16 && vi.bits_per_pixel != 32) {
        fprintf(stderr, "unsupported framebuffer depth: %u bpp\n",
                vi.bits_per_pixel);
        return -1;
    }
    if (vi.xres < SW || vi.yres < SH) {
        fprintf(stderr,
                "screen is %ux%u but the game needs %dx%d "
                "(is the display rotated to landscape?)\n",
                vi.xres, vi.yres, SW, SH);
        return -1;
    }
    fb_len = (size_t)fi.line_length * vi.yres_virtual;
    fb_mem = mmap(NULL, fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb_mem == MAP_FAILED) {
        perror("mmap framebuffer");
        return -1;
    }
    scale = (int)(vi.xres / SW) < (int)(vi.yres / SH) ? (int)(vi.xres / SW)
                                                      : (int)(vi.yres / SH);
    off_x = ((int)vi.xres - SW * scale) / 2;
    off_y = ((int)vi.yres - SH * scale) / 2;
    memset(fb_mem, 0, fb_len);
    build_lut();

    find_keyboards();
    if (!n_kbd) {
        fprintf(stderr, "no keyboard found in /dev/input "
                        "(try sudo, or add yourself to the input group)\n");
        return -1;
    }

    if (!from_launcher)
        tty_fd = open("/dev/tty0", O_RDWR);
    if (tty_fd >= 0)
        ioctl(tty_fd, KDSETMODE, KD_GRAPHICS); /* hide the text cursor */

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);
    if (getenv("DUNGEONCODER_SPEAKER"))
        spk_devs[0] = getenv("DUNGEONCODER_SPEAKER");
    spk_next();
    clock_gettime(CLOCK_MONOTONIC, &next_frame);
    return 0;
}

void plat_shutdown(void)
{
    spk_stop();
    for (int i = 0; i < n_kbd; i++) {
        if (!from_launcher)
            ioctl(kbd[i], EVIOCGRAB, 0);
        close(kbd[i]);
    }
    if (tty_fd >= 0) {
        ioctl(tty_fd, KDSETMODE, KD_TEXT);
        close(tty_fd);
    }
    if (fb_mem && fb_mem != MAP_FAILED) {
        memset(fb_mem, 0, fb_len);
        munmap(fb_mem, fb_len);
    }
    if (fb_fd >= 0)
        close(fb_fd);
}

void plat_present(const uint16_t *fb)
{
    for (int y = 0; y < SH; y++) {
        const uint16_t *src = fb + y * SW;
        for (int sy = 0; sy < scale; sy++) {
            uint8_t *row = fb_mem +
                           (size_t)(vi.yoffset + off_y + y * scale + sy) *
                               fi.line_length +
                           (size_t)(vi.xoffset + off_x) *
                               (vi.bits_per_pixel / 8);
            if (native565 && scale == 1) {
                memcpy(row, src, SW * sizeof(uint16_t));
            } else if (vi.bits_per_pixel == 16) {
                uint16_t *d = (uint16_t *)row;
                for (int x = 0; x < SW; x++)
                    for (int sx = 0; sx < scale; sx++)
                        *d++ = (uint16_t)lut[src[x]];
            } else {
                uint32_t *d = (uint32_t *)row;
                for (int x = 0; x < SW; x++)
                    for (int sx = 0; sx < scale; sx++)
                        *d++ = lut[src[x]];
            }
        }
    }
}

static int map_key(int code)
{
    static const struct { int code; int key; } table[] = {
        { KEY_A, 'A' }, { KEY_B, 'B' }, { KEY_C, 'C' }, { KEY_D, 'D' },
        { KEY_E, 'E' }, { KEY_F, 'F' }, { KEY_G, 'G' }, { KEY_H, 'H' },
        { KEY_I, 'I' }, { KEY_J, 'J' }, { KEY_K, 'K' }, { KEY_L, 'L' },
        { KEY_M, 'M' }, { KEY_N, 'N' }, { KEY_O, 'O' }, { KEY_P, 'P' },
        { KEY_Q, 'Q' }, { KEY_R, 'R' }, { KEY_S, 'S' }, { KEY_T, 'T' },
        { KEY_U, 'U' }, { KEY_V, 'V' }, { KEY_W, 'W' }, { KEY_X, 'X' },
        { KEY_Y, 'Y' }, { KEY_Z, 'Z' }, { KEY_1, '1' }, { KEY_2, '2' },
        { KEY_3, '3' }, { KEY_4, '4' }, { KEY_5, '5' }, { KEY_6, '6' },
        { KEY_7, '7' }, { KEY_8, '8' }, { KEY_9, '9' }, { KEY_0, '0' },
        { KEY_SEMICOLON, ';' }, { KEY_DOT, '.' }, { KEY_COMMA, ',' },
        { KEY_SLASH, '/' }, { KEY_SPACE, ' ' },
        { KEY_ENTER, K_ENTER }, { KEY_KPENTER, K_ENTER },
        { KEY_BACKSPACE, K_BACK }, { KEY_DELETE, K_BACK },
        { KEY_ESC, K_ESC }, { KEY_GRAVE, K_ESC },
        { KEY_UP, K_UP }, { KEY_DOWN, K_DOWN },
        { KEY_LEFT, K_LEFT }, { KEY_RIGHT, K_RIGHT },
    };
    for (unsigned i = 0; i < sizeof table / sizeof table[0]; i++)
        if (table[i].code == code)
            return table[i].key;
    return 0;
}

int plat_poll(void)
{
    if (got_signal)
        return K_QUIT;
    for (int i = 0; i < n_kbd; i++) {
        struct input_event ev;
        while (read(kbd[i], &ev, sizeof ev) == (ssize_t)sizeof ev) {
            /* value 1 = press, 2 = auto-repeat */
            if (ev.type == EV_KEY && (ev.value == 1 || ev.value == 2)) {
                int k = map_key(ev.code);
                if (k)
                    return k;
            }
        }
    }
    return 0;
}

void plat_wait_frame(void)
{
    struct timespec now;

    spk_pump();
    next_frame.tv_nsec += 33333333L;
    if (next_frame.tv_nsec >= 1000000000L) {
        next_frame.tv_nsec -= 1000000000L;
        next_frame.tv_sec++;
    }
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec > next_frame.tv_sec ||
        (now.tv_sec == next_frame.tv_sec && now.tv_nsec > next_frame.tv_nsec))
        next_frame = now; /* running late: don't try to catch up */
    else
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next_frame, NULL);
}
