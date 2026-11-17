#if defined(__linux__) || defined(__gnu_linux__)

#include "platform.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

static void to_lower_inplace(char *s) {
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static int file_has_str(const char *path, const char *str) {
    if (!path || !str) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char buf[512];
    int found = 0;
    while (fgets(buf, sizeof(buf), f)) {
        if (strstr(buf, str)) {
            found = 1;
            break;
        }
    }
    fclose(f);
    return found;
}

static int detect_hyggshi(char *custom_name, size_t custom_sz) {
    if (custom_name && custom_sz > 0) custom_name[0] = '\0';
    FILE *hf = fopen("/etc/hyggshi-release", "r");
    if (hf) {
        char buf[128];
        if (fgets(buf, sizeof(buf), hf)) {
            util_trim(buf);
            if (buf[0] != '\0' && custom_name && custom_sz > 0) {
                snprintf(custom_name, custom_sz, "%s", buf);
            }
        }
        fclose(hf);
        return 1;
    }
    const char *xdg_de = getenv("XDG_CURRENT_DESKTOP");
    const char *session = getenv("DESKTOP_SESSION");
    if (xdg_de && (strstr(xdg_de, "HDE") || strstr(xdg_de, "hde") || strstr(xdg_de, "Hyggshi") || strstr(xdg_de, "hyggshi"))) return 1;
    if (session && (strstr(session, "hde") || strstr(session, "hyggshi"))) return 1;
    if (access("/etc/apt/sources.list.d/hyggshi.list", F_OK) == 0) return 1;
    if (access("/usr/share/hde", F_OK) == 0) return 1;
    if (access("/etc/xdg/xdg-hde", F_OK) == 0) return 1;
    return 0;
}

static const char *detect_ubuntu_flavor(void) {
    /* 1. Check installer media info */
    if (file_has_str("/var/log/installer/media-info", "Ubuntu MATE")) return "ubuntu-mate";
    if (file_has_str("/var/log/installer/media-info", "Ubuntu Cinnamon")) return "ubuntu-cinnamon";
    if (file_has_str("/var/log/installer/media-info", "Ubuntu Unity")) return "ubuntu-unity";
    if (file_has_str("/var/log/installer/media-info", "Lubuntu")) return "lubuntu";
    if (file_has_str("/var/log/installer/media-info", "Kubuntu")) return "kubuntu";
    if (file_has_str("/var/log/installer/media-info", "Xubuntu")) return "xubuntu";

    /* 2. Check flavor-specific configuration directories */
    if (access("/etc/xdg/xdg-ubuntu-mate", F_OK) == 0) return "ubuntu-mate";
    if (access("/etc/xdg/xdg-ubuntucinnamon", F_OK) == 0) return "ubuntu-cinnamon";
    if (access("/etc/xdg/xdg-ubuntu-unity", F_OK) == 0) return "ubuntu-unity";
    if (access("/etc/xdg/xdg-lubuntu", F_OK) == 0) return "lubuntu";
    if (access("/etc/xdg/xdg-kubuntu", F_OK) == 0) return "kubuntu";
    if (access("/etc/xdg/xdg-xubuntu", F_OK) == 0) return "xubuntu";

    /* 3. Check environment variables */
    const char *xdg_de = getenv("XDG_CURRENT_DESKTOP");
    const char *session = getenv("DESKTOP_SESSION");
    const char *xdg_config = getenv("XDG_CONFIG_DIRS");

    if (xdg_de) {
        if (strstr(xdg_de, "MATE") || strstr(xdg_de, "mate"))
            return "ubuntu-mate";
        if (strstr(xdg_de, "Cinnamon") || strstr(xdg_de, "cinnamon"))
            return "ubuntu-cinnamon";
        if (strstr(xdg_de, "Unity") || strstr(xdg_de, "unity"))
            return "ubuntu-unity";
        if (strstr(xdg_de, "LXQt") || strstr(xdg_de, "lxqt") || strstr(xdg_de, "Lubuntu") || strstr(xdg_de, "lubuntu"))
            return "lubuntu";
        if (strstr(xdg_de, "KDE") || strstr(xdg_de, "plasma") || strstr(xdg_de, "Kubuntu") || strstr(xdg_de, "kubuntu"))
            return "kubuntu";
        if (strstr(xdg_de, "XFCE") || strstr(xdg_de, "xfce") || strstr(xdg_de, "Xubuntu") || strstr(xdg_de, "xubuntu"))
            return "xubuntu";
    }

    if (session) {
        if (strstr(session, "mate")) return "ubuntu-mate";
        if (strstr(session, "cinnamon")) return "ubuntu-cinnamon";
        if (strstr(session, "unity")) return "ubuntu-unity";
        if (strstr(session, "lubuntu") || strstr(session, "LXQt") || strstr(session, "lxqt")) return "lubuntu";
        if (strstr(session, "kubuntu") || strstr(session, "plasma")) return "kubuntu";
        if (strstr(session, "xubuntu") || strstr(session, "xfce")) return "xubuntu";
    }

    if (xdg_config) {
        if (strstr(xdg_config, "ubuntu-mate")) return "ubuntu-mate";
        if (strstr(xdg_config, "ubuntucinnamon")) return "ubuntu-cinnamon";
        if (strstr(xdg_config, "ubuntu-unity")) return "ubuntu-unity";
        if (strstr(xdg_config, "lubuntu")) return "lubuntu";
        if (strstr(xdg_config, "kubuntu")) return "kubuntu";
        if (strstr(xdg_config, "xubuntu")) return "xubuntu";
    }

    return NULL;
}

void platform_get_os(char *out, size_t size,
                      char *distro_id, size_t distro_id_size,
                      char *distro_id_like, size_t distro_id_like_size) {
    if (!out || size == 0) return;
    const char *fallback_os = "Linux";
    if (distro_id && distro_id_size > 0) {
        snprintf(distro_id, distro_id_size, "tux");
    }
    if (distro_id_like && distro_id_like_size > 0) {
        distro_id_like[0] = '\0';
    }

    FILE *f = fopen("/etc/os-release", "r");
    if (!f) f = fopen("/usr/lib/os-release", "r");

    if (!f) {
        snprintf(out, size, "%s", fallback_os);
        return;
    }

    char pretty[160] = "";
    char name[128] = "";
    char version[128] = "";
    char id[64] = "";
    char id_like[256] = "";
    char line[256];

    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;

        size_t keylen = (size_t)(eq - line);
        if (keylen >= sizeof(line)) keylen = sizeof(line) - 1;
        char key[64] = "";
        if (keylen >= sizeof(key)) keylen = sizeof(key) - 1;
        memcpy(key, line, keylen);
        key[keylen] = '\0';

        /* Value: strip trailing newline/CR and surrounding quotes (double or single). */
        char *val = eq + 1;
        size_t vlen = strlen(val);
        while (vlen > 0 && (val[vlen-1] == '\n' || val[vlen-1] == '\r' || val[vlen-1] == ' ' || val[vlen-1] == '\t')) {
            val[vlen-1] = '\0';
            vlen--;
        }
        while (*val == ' ' || *val == '\t') {
            val++;
            vlen--;
        }
        while (vlen >= 2 && ((val[0] == '"' && val[vlen-1] == '"') || (val[0] == '\'' && val[vlen-1] == '\''))) {
            val[vlen-1] = '\0';
            val++;
            vlen -= 2;
            while (vlen > 0 && (val[vlen-1] == ' ' || val[vlen-1] == '\t')) {
                val[vlen-1] = '\0';
                vlen--;
            }
            while (*val == ' ' || *val == '\t') {
                val++;
                vlen--;
            }
        }

        if (keylen == 11 && strcmp(key, "PRETTY_NAME") == 0) {
            snprintf(pretty, sizeof(pretty), "%s", val);
        } else if (keylen == 4 && strcmp(key, "NAME") == 0) {
            snprintf(name, sizeof(name), "%s", val);
        } else if (keylen == 7 && strcmp(key, "VERSION") == 0) {
            snprintf(version, sizeof(version), "%s", val);
        } else if (keylen == 2 && strcmp(key, "ID") == 0) {
            snprintf(id, sizeof(id), "%s", val);
        } else if (keylen == 7 && strcmp(key, "ID_LIKE") == 0) {
            snprintf(id_like, sizeof(id_like), "%s", val);
        }
    }
    fclose(f);

    /* Preferred: PRETTY_NAME. Otherwise compose NAME + VERSION. */
    if (pretty[0] != '\0') {
        snprintf(out, size, "%s", pretty);
    } else if (name[0] != '\0') {
        if (version[0] != '\0')
            snprintf(out, size, "%s %s", name, version);
        else
            snprintf(out, size, "%s", name);
    } else {
        snprintf(out, size, "%s", fallback_os);
    }

    /* ID drives the logo database lookup. Normalize to lowercase since the
     * os-release spec requires lowercase IDs, but be defensive about
     * malformed files. */
    if (distro_id && distro_id_size > 0 && id[0] != '\0') {
        snprintf(distro_id, distro_id_size, "%s", id);
        to_lower_inplace(distro_id);
    }

    /* ID_LIKE is carried separately and verbatim (still space-separated).
     * It is a fallback list only -- logo_load() must try distro_id first
     * and only walk this list if that lookup misses. It must never be
     * written into distro_id or otherwise override it. */
    if (distro_id_like && distro_id_like_size > 0 && id_like[0] != '\0') {
        snprintf(distro_id_like, distro_id_like_size, "%s", id_like);
        to_lower_inplace(distro_id_like);
    }

    /* Check for Hyggshi OS */
    char hyggshi_name[128] = "";
    if (detect_hyggshi(hyggshi_name, sizeof(hyggshi_name)) || (distro_id && strcmp(distro_id, "hyggshi") == 0)) {
        if (distro_id && distro_id_size > 0) {
            snprintf(distro_id, distro_id_size, "hyggshi");
        }
        if (hyggshi_name[0] != '\0') {
            snprintf(out, size, "%s", hyggshi_name);
        } else if (strncmp(out, "Ubuntu", 6) == 0) {
            char rest[256];
            snprintf(rest, sizeof(rest), "%s", out + 6);
            snprintf(out, size, "Hyggshi OS%s", rest);
        } else if (version[0] != '\0') {
            snprintf(out, size, "Hyggshi OS %s", version);
        } else if (name[0] != '\0' && strcmp(name, "Ubuntu") != 0 && strcmp(name, "Linux") != 0) {
            snprintf(out, size, "Hyggshi OS (%s)", name);
        } else {
            snprintf(out, size, "Hyggshi OS");
        }

        if (distro_id_like && distro_id_like_size > 0) {
            snprintf(distro_id_like, distro_id_like_size, "ubuntu debian");
        }
        return;
    }

    /* If base distro is Ubuntu, detect official flavors (Lubuntu, Kubuntu, Xubuntu) */
    if (distro_id && strcmp(distro_id, "ubuntu") == 0) {
        const char *flavor = detect_ubuntu_flavor();
        if (flavor) {
            snprintf(distro_id, distro_id_size, "%s", flavor);

            const char *flavor_name = "Ubuntu";
            if (strcmp(flavor, "lubuntu") == 0) flavor_name = "Lubuntu";
            else if (strcmp(flavor, "kubuntu") == 0) flavor_name = "Kubuntu";
            else if (strcmp(flavor, "xubuntu") == 0) flavor_name = "Xubuntu";
            else if (strcmp(flavor, "ubuntu-mate") == 0) flavor_name = "Ubuntu MATE";
            else if (strcmp(flavor, "ubuntu-cinnamon") == 0) flavor_name = "Ubuntu Cinnamon";
            else if (strcmp(flavor, "ubuntu-unity") == 0) flavor_name = "Ubuntu Unity";

            if (strncmp(out, "Ubuntu", 6) == 0) {
                char rest[256];
                snprintf(rest, sizeof(rest), "%s", out + 6);
                snprintf(out, size, "%s%s", flavor_name, rest);
            } else if (version[0] != '\0') {
                snprintf(out, size, "%s %s", flavor_name, version);
            } else {
                snprintf(out, size, "%s", flavor_name);
            }

            /* Ensure ubuntu is in distro_id_like so fallback logos work */
            if (distro_id_like && distro_id_like_size > 0) {
                if (strstr(distro_id_like, "ubuntu") == NULL) {
                    char old_like[256];
                    snprintf(old_like, sizeof(old_like), "%s", distro_id_like);
                    if (old_like[0] != '\0')
                        snprintf(distro_id_like, distro_id_like_size, "ubuntu %s", old_like);
                    else
                        snprintf(distro_id_like, distro_id_like_size, "ubuntu");
                }
            }
        }
    }
}

#endif
