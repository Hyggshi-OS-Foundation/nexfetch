#include "nexfetch.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>   /* getpid(), access(), usleep() */
#include <time.h>     /* time() */
#include <signal.h>   /* sigaction() */
#else
#include <process.h>  /* _getpid() */
#define getpid _getpid
#define strtok_r strtok_s
#endif

extern size_t ansi_visible_length(const char *str);

/* -------------------------------------------------------------------------
 * Logo border helpers for animated GIF playback
 * ------------------------------------------------------------------------- */
#define LB_COLOR "[1;36m"
#define LB_RESET "[0m"

static void _border_h(size_t content_w, const char *left, const char *right);
static void _border_line(const char *line, size_t content_w);

static void _border_h(size_t content_w, const char *left, const char *right) {
    printf("%s%s", LB_COLOR, left);
    for (size_t i = 0; i < content_w; i++) printf("─");
    printf("%s%s", right, LB_RESET);
}

static void _border_line(const char *line, size_t content_w) {
    printf("%s│%s", LB_COLOR, LB_RESET);
    if (line && line[0]) {
        printf("%s", line);
        size_t vis = ansi_visible_length(line);
        if (vis < content_w) {
            for (size_t i = 0; i < content_w - vis; i++) putchar(' ');
        }
    } else {
        for (size_t i = 0; i < content_w; i++) putchar(' ');
    }
    printf("%s│%s", LB_COLOR, LB_RESET);
}


/* Strip ESC [ ? … h/l  (cursor-hide/show and other private-mode codes) */
static void strip_private_modes(char *buf) {
    char out[MAX_LOGO_LINE_LEN];
    char *dst = out;
    unsigned char *src = (unsigned char *)buf;

    while (*src) {
        if (*src == 0x1B && *(src+1) == '[' && *(src+2) == '?') {
            src += 2;
            while (*src >= 0x30 && *src <= 0x3F) src++;
            while (*src >= 0x20 && *src <= 0x2F) src++;
            if (*src >= 0x40 && *src <= 0x7E) src++;
        } else {
            *dst++ = (char)*src++;
        }
    }
    *dst = '\0';
    memcpy(buf, out, (size_t)(dst - out) + 1);
}

/* Store one logo line: strip control codes, expand text escapes, save. */
static int store_line(char *buf, int line_count,
                      char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    size_t len = strlen(buf);
    if (len > 0 && buf[len - 1] == '\n') { buf[len - 1] = '\0'; len--; }

    strip_private_modes(buf);
    util_expand_escapes(buf);   /* handle literal \033 in text logos */

    /* Check if visible content after stripping private codes */
    const char *check = buf;
    while (*check == ' ') check++;

    if (*check == '\0') {
        /* blank line: keep as spacer only after first content line */
        if (line_count > 0) {
            logo_lines[line_count][0] = '\0';
            return 1;
        }
        return 0;
    }

    snprintf(logo_lines[line_count], MAX_LOGO_LINE_LEN, "%s", buf);
    return 1;
}

/* -------------------------------------------------------------------------
 * logo_gif_animate() -- in-place animated GIF playback in the logo area
 *
 * Called AFTER the initial static nexfetch render. Uses ffmpeg to extract
 * every frame of the GIF into a temp directory, then loops through them via
 * chafa, repositioning the cursor to the logo area for each frame so the
 * info text panel to the right stays visible and untouched.
 *
 * Parameters:
 *   path          - path to the .gif file (same as custom_logo_path)
 *   logo_width    - target column width for chafa (must match load_image's width)
 *   logo_height   - number of terminal rows the logo occupies (= logo_count)
 *   duration_secs - seconds to play; 0 = loop indefinitely until Ctrl+C
 * -------------------------------------------------------------------------*/
#ifndef _WIN32
static volatile sig_atomic_t s_anim_stop = 0;

static void anim_sigint_handler(int sig) {
    (void)sig;
    s_anim_stop = 1;
}

/* Run a shell cleanup command and discard the return value deliberately.
 * Using "if (system()) {}" satisfies -Wunused-result (the return value is
 * read by the condition) while making it obvious we don't act on it. */
static void run_shell(const char *cmd) { if (system(cmd)) { /* ignored */ } }

void logo_gif_animate(const char *path, int logo_width, int logo_height,
                      int duration_secs, int fps) {
    if (!path || !path[0] || logo_width <= 0 || logo_height <= 0) return;

    char tmp_dir[256];
    snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/nexfetch_anim_%d", (int)getpid());

    char cmd[1280];
    snprintf(cmd, sizeof(cmd), "mkdir -p '%s' 2>/dev/null", tmp_dir);
    if (system(cmd) != 0) return;

    /* Extract frames using ffmpeg */
    snprintf(cmd, sizeof(cmd),
        "ffmpeg -y -loglevel quiet -i '%s' -vsync 0 '%s/f%%04d.png' 2>/dev/null",
        path, tmp_dir);
    if (system(cmd) != 0) {
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' 2>/dev/null", tmp_dir);
        run_shell(cmd);
        return;
    }

    /* Count frames */
    int frame_count = 0;
    char frame_path[512];
    for (;;) {
        snprintf(frame_path, sizeof(frame_path), "%s/f%04d.png", tmp_dir, frame_count + 1);
        if (access(frame_path, F_OK) != 0) break;
        if (++frame_count >= 999) break;
    }
    if (frame_count == 0) {
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' 2>/dev/null", tmp_dir);
        run_shell(cmd);
        return;
    }

    /* PRE-RENDER: Chafa all frames into RAM once */
    typedef struct {
        char lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN];
        int line_count;
    } FrameBuffer;

    FrameBuffer *frames = calloc((size_t)frame_count, sizeof(FrameBuffer));
    if (!frames) {
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' 2>/dev/null", tmp_dir);
        run_shell(cmd);
        return;
    }

    for (int f = 0; f < frame_count; f++) {
        snprintf(frame_path, sizeof(frame_path), "%s/f%04d.png", tmp_dir, f + 1);
        char chafa_cmd[1024];
        snprintf(chafa_cmd, sizeof(chafa_cmd),
            "chafa --animate=off --size %dx%d --format symbols '%s' 2>/dev/null",
            logo_width, logo_height, frame_path);

        FILE *fp = popen(chafa_cmd, "r");
        if (fp) {
            char line[MAX_LOGO_LINE_LEN * 4];
            int row = 0;
            while (fgets(line, sizeof(line), fp) && row < MAX_LOGO_LINES) {
                size_t len = strlen(line);
                if (len > 0 && line[len - 1] == '\n') line[--len] = '\0';
                strip_private_modes(line);
                snprintf(frames[f].lines[row], MAX_LOGO_LINE_LEN, "%s", line);
                row++;
            }
            frames[f].line_count = row;
            pclose(fp);
        }
    }

    /* Clean up temp frames immediately after pre-render */
    snprintf(cmd, sizeof(cmd), "rm -rf '%s' 2>/dev/null", tmp_dir);
    run_shell(cmd);

    /* Install SIGINT handler */
    struct sigaction sa_old, sa_new;
    sa_new.sa_handler = anim_sigint_handler;
    sigemptyset(&sa_new.sa_mask);
    sa_new.sa_flags = 0;
    sigaction(SIGINT, &sa_new, &sa_old);
    s_anim_stop = 0;

    /* Hide cursor for flicker-free animation */
    fputs("\033[?25l", stdout);
    fflush(stdout);

    time_t start_t = time(NULL);
    int frame_idx = 0;
    size_t content_w = (size_t)logo_width;

    /* Animation loop: blit pre-rendered frames at 60 FPS */
    while (!s_anim_stop) {
        if (duration_secs > 0 && (int)(time(NULL) - start_t) >= duration_secs) break;

        FrameBuffer *fb = &frames[frame_idx];
        int rows = fb->line_count < logo_height ? fb->line_count : logo_height;

        /* Top border */
        printf("\033[1;1H");
        _border_h(content_w, "╭", "╮");

        /* Content lines */
        for (int r = 0; r < rows; r++) {
            printf("\033[%d;1H", r + 2);
            _border_line(fb->lines[r], content_w);
            printf("\033[0m");
        }

        /* Pad missing lines */
        for (int r = rows; r < logo_height; r++) {
            printf("\033[%d;1H", r + 2);
            _border_line("", content_w);
        }

        /* Bottom border */
        printf("\033[%d;1H", logo_height + 2);
        _border_h(content_w, "╰", "╯");

        fflush(stdout);
        int usec = fps > 0 ? (1000000 / fps) : 16666;
        usleep(usec);

        frame_idx = (frame_idx + 1) % frame_count;
    }

    /* Restore cursor visibility and move below the animated area */
    fputs("\033[?25h", stdout);
    printf("\033[%d;1H\n", logo_height + 3);
    fflush(stdout);

    /* Restore original SIGINT handler */
    sigaction(SIGINT, &sa_old, NULL);
    free(frames);
}

#else
/* Stub: animated GIF logos not yet supported on Windows */
void logo_gif_animate(const char *path, int logo_width, int logo_height,
                      int duration_secs, int fps) {
    (void)path; (void)logo_width; (void)logo_height; (void)duration_secs;
}
#endif

/*
 * Load logo from a .txt file (plain ANSI art).
 */
static int load_txt(const char *path,
                    char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;

    int count = 0;
    char buf[MAX_LOGO_LINE_LEN * 4];

    while (fgets(buf, sizeof(buf), f) && count < MAX_LOGO_LINES) {
        if (store_line(buf, count, logo_lines)) count++;
    }
    fclose(f);

    /* Trim trailing blank lines */
    while (count > 0 && logo_lines[count - 1][0] == '\0') count--;
    return count;
}

/*
 * Load logo from an image file (PNG/JPG/GIF/…) by piping it through chafa.
 * chafa converts the image to ANSI art on stdout.
 *
 * --animate=off ensures animated GIFs are rendered as a single still frame
 * (the first frame) instead of attempting terminal animation, which would
 * conflict with nexfetch's static overlay layout and leave the terminal in
 * an inconsistent state after exit.
 */
static int load_image(const char *path, int logo_width,
                      char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    int width = (logo_width > 0) ? logo_width : 32;

    char cmd[1024];
    snprintf(cmd, sizeof(cmd),
        "chafa --animate=off --size %dx%d --format symbols '%s' 2>/dev/null",
        width, MAX_LOGO_LINES, path);

    FILE *fp = popen(cmd, "r");
    if (!fp) return 0;

    int count = 0;
    char buf[MAX_LOGO_LINE_LEN * 4];

    while (fgets(buf, sizeof(buf), fp) && count < MAX_LOGO_LINES) {
        if (store_line(buf, count, logo_lines)) count++;
    }
    pclose(fp);

    /* Trim trailing blank lines */
    while (count > 0 && logo_lines[count - 1][0] == '\0') count--;
    return count;
}

/*
 * Load logo from a video file (MP4/MKV/…) by extracting the first frame
 * with ffmpeg, then rendering it through chafa like a regular image.
 * The temp file is cleaned up after conversion.
 */
static int load_video(const char *path, int logo_width,
                      char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    /* Build a unique temp path to avoid clashes when running concurrently */
    char tmp_path[256];
    snprintf(tmp_path, sizeof(tmp_path), "/tmp/nexfetch_logo_%d.png", (int)getpid());

    /* Extract the very first video frame as PNG via ffmpeg */
    char cmd[1280];
    snprintf(cmd, sizeof(cmd),
        "ffmpeg -y -loglevel quiet -i '%s' -vframes 1 '%s' 2>/dev/null",
        path, tmp_path);

    int rc = system(cmd);
    if (rc != 0) return 0;   /* ffmpeg not found or failed */

    int n = load_image(tmp_path, logo_width, logo_lines);

    /* Clean up temp file regardless of result */
    remove(tmp_path);
    return n;
}

/* -------------------------------------------------------------------------
 * Logo database
 *
 * Pipeline (nexfetch 1.2.0):
 *
 *   /etc/os-release
 *         |
 *     parse ID  (+ ID_LIKE, kept separate)
 *         |
 *     logo database   <-- this section
 *         |
 *   read remaining os-release fields (module_detect_os, unchanged)
 *         |
 *       render
 *
 * The database has two tiers, tried in order for a given id:
 *
 *   1. Convention lookup: logos/<id>.txt. This is the ONLY thing a new
 *      distro needs -- drop a file named after its os-release ID into
 *      logos/ and it is picked up automatically. No code changes, no
 *      new if/else branch.
 *
 *   2. Alias table: a plain data table for the handful of logo files
 *      that predate the <id>.txt convention (mixed case, suffixes,
 *      etc.) and haven't been renamed. Adding an entry here is a single
 *      data row, not new branching logic.
 *
 * ID_LIKE is consulted only after BOTH tiers miss for the real ID, by
 * walking its space-separated tokens through the same two tiers. It is
 * a fallback chain and must never be tried before, or instead of, ID.
 * ------------------------------------------------------------------------- */
typedef struct {
    const char *id;       /* os-release ID this alias applies to */
    const char *filename; /* actual file under logos/ */
} LogoAlias;

static const LogoAlias LOGO_ALIASES[] = {
    { "hyggshi",             "hyggshi_OS.txt"       },
    { "nixos",               "NixOS.txt"            },
    { "manjaro",             "Manjaro.txt"          },
    { "zorin",               "Zorin.txt"            },
    { "cachyos",             "CachyOS.txt"          },
    { "bazzite",             "Bazzite_Logo.txt"     },
    { "caramos",             "CaramOS.txt"          },
    { "lubuntu",             "Lubuntu.txt"          },
    { "kubuntu",             "kubuntu.txt"          },
    { "gentoo",              "Gentoo.txt"           },
    { "slax",                "Slax.txt"             },
    { "endeavouros",         "endeavouros-linux.txt"},
    { "endeavour",           "endeavouros-linux.txt"},
    { "rocky",               "rocky.txt"            },
    { "rockylinux",          "rocky.txt"            },
    { "centos",              "centos.txt"           },
    { "centos-stream",       "centos.txt"           },
    { "centosstream",        "centos.txt"           },
    { "almalinux",           "almalinux.txt"        },
    { "alma",                "almalinux.txt"        },
    { "ubuntu-mate",         "ubuntu-mate.txt"      },
    { "ubuntumate",          "ubuntu-mate.txt"      },
    { "ubuntu-cinnamon",     "ubuntu-cinnamon.txt"  },
    { "ubuntucinnamon",      "ubuntu-cinnamon.txt"  },
    { "ubuntu-unity",        "ubuntu-unity.txt"     },
    { "ubuntuunity",         "ubuntu-unity.txt"     },
    { "xubuntu",             "xubuntu-linux.txt"    },
    { "linuxmint",           "linux_mint.txt"       },
    { "void",                "void-linux.txt"       },
    { "opensuse-tumbleweed", "opensuse.txt"         },
    { "opensuse-leap",       "opensuse.txt"         },
    { "opensuse",            "opensuse.txt"         },
    { "suse",                "opensuse.txt"         },
    { "macos",               "mac-os.txt"           },
    { "darwin",              "mac-os.txt"           },
    { "windows",             "Windows_logo_11.txt"  },
    { "windows11",           "Windows_logo_11.txt"  },
    { "windows10",           "Windows-10.txt"       },
};
#define LOGO_ALIAS_COUNT (sizeof(LOGO_ALIASES) / sizeof(LOGO_ALIASES[0]))

/* Try to load a logo for one candidate id: convention path first,
 * then the alias table. Returns line count, or 0 if nothing matched. */
static int logo_try_id(const char *id,
                       char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    if (!id || !id[0]) return 0;
    char path[512];

    /* Tier 1: convention -- logos/<id>.txt (system, then local tree). */
    snprintf(path, sizeof(path), "/usr/share/nexfetch/logos/%s.txt", id);
    int n = load_txt(path, logo_lines);
    if (n <= 0) {
        snprintf(path, sizeof(path), "logos/%s.txt", id);
        n = load_txt(path, logo_lines);
    }
    if (n > 0) return n;

    /* Tier 2: alias table for legacy/irregular filenames. */
    for (size_t i = 0; i < LOGO_ALIAS_COUNT; i++) {
        if (strcmp(LOGO_ALIASES[i].id, id) != 0) continue;

        snprintf(path, sizeof(path), "/usr/share/nexfetch/logos/%s", LOGO_ALIASES[i].filename);
        n = load_txt(path, logo_lines);
        if (n <= 0) {
            snprintf(path, sizeof(path), "logos/%s", LOGO_ALIASES[i].filename);
            n = load_txt(path, logo_lines);
        }
        if (n > 0) return n;
        break; /* id only ever has one alias row */
    }

    return 0;
}

/* Walk a space-separated ID_LIKE list, trying each token via logo_try_id().
 * Fallback only -- caller must have already tried the real ID first. */
static int logo_try_id_like(const char *id_like,
                            char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {
    if (!id_like || !id_like[0]) return 0;

    char buf[256];
    snprintf(buf, sizeof(buf), "%s", id_like);

    char *saveptr = NULL;
    for (char *tok = strtok_r(buf, " ", &saveptr); tok; tok = strtok_r(NULL, " ", &saveptr)) {
        int n = logo_try_id(tok, logo_lines);
        if (n > 0) return n;
    }
    return 0;
}

/*
 * Public entry point.
 * Priority:
 *   1. config.json "logo" path (image or txt)
 *   2. --logo CLI flag  (already stored in g_config.custom_logo_path)
 *   3. logo database keyed on ID          (logo_try_id)
 *   4. logo database keyed on ID_LIKE      (logo_try_id_like -- fallback only)
 *   5. Fallback: logos/tux.txt for unmatched Linux distros,
 *      logos/nexfetch.txt for unmatched non-Linux platforms (macOS, Windows)
 */
int logo_load(const char *distro_id, const char *distro_id_like,
              char logo_lines[MAX_LOGO_LINES][MAX_LOGO_LINE_LEN]) {

    /* --- Custom logo from config or CLI flag -------------------------------- */
    if (g_config.custom_logo_path[0] != '\0') {
        const char *path = g_config.custom_logo_path;

        if (g_config.logo_is_video) {
            int n = load_video(path, g_config.logo_width, logo_lines);
            if (n <= 0 && path[0] != '/') {
                char sys_path[1024];
                snprintf(sys_path, sizeof(sys_path), "/usr/share/nexfetch/%s", path);
                n = load_video(sys_path, g_config.logo_width, logo_lines);
            }
            if (n > 0) return n;
            /* fall through to distro default if ffmpeg/chafa fails */
        } else if (g_config.logo_is_image) {
            int n = load_image(path, g_config.logo_width, logo_lines);
            if (n <= 0 && path[0] != '/') {
                char sys_path[1024];
                snprintf(sys_path, sizeof(sys_path), "/usr/share/nexfetch/%s", path);
                n = load_image(sys_path, g_config.logo_width, logo_lines);
            }
            if (n > 0) return n;
            /* fall through to distro default if chafa fails */
        } else {
            int n = load_txt(path, logo_lines);
            if (n <= 0 && path[0] != '/') {
                char sys_path[1024];
                snprintf(sys_path, sizeof(sys_path), "/usr/share/nexfetch/%s", path);
                n = load_txt(sys_path, logo_lines);
            }
            if (n > 0) return n;
        }
    }

    /* --- Distro logo from the logo database --------------------------------- */
    const char *distro = distro_id && distro_id[0] ? distro_id : "tux";

    /* 1. Real ID first, always. */
    int n = logo_try_id(distro, logo_lines);
    if (n > 0) return n;

    /* 2. ID_LIKE only as a fallback when the real ID has no logo of its own
     *    (e.g. an unknown Ubuntu/Debian derivative can still show the
     *    Ubuntu or Debian logo instead of falling straight to Tux). */
    n = logo_try_id_like(distro_id_like, logo_lines);
    if (n > 0) return n;

    /* Fallback:
     *   - Linux distros with no dedicated art (e.g. an uncommon distro not
     *     yet in logos/) fall back to Tux, the mascot for the whole family.
     *   - Non-Linux platforms (macOS, Windows) have no such family mascot
     *     to borrow -- showing Tux for them is actively misleading (a
     *     Windows or macOS run should never look like Linux). Fall back to
     *     nexfetch's own project logo instead. */
    if (strcmp(distro, "macos") == 0 || strcmp(distro, "windows") == 0) {
        n = load_txt("/usr/share/nexfetch/logos/nexfetch.txt", logo_lines);
        if (n <= 0) n = load_txt("logos/nexfetch.txt", logo_lines);
        if (n > 0) return n;
    } else if (strcmp(distro, "tux") != 0) {
        n = load_txt("/usr/share/nexfetch/logos/tux.txt", logo_lines);
        if (n <= 0) n = load_txt("logos/tux.txt", logo_lines);
        if (n > 0) return n;
    } else {
        /* distro == "tux": already failed above, nothing more to try */
    }

    return 0;
}
