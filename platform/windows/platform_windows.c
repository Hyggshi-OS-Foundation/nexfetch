#if defined(_WIN32)

#include "platform.h"
#include <stdio.h>

void platform_get_os(char *out, size_t size,
                      char *distro_id, size_t distro_id_size,
                      char *distro_id_like, size_t distro_id_like_size) {
    snprintf(out, size, "Windows");
    if (distro_id) snprintf(distro_id, distro_id_size, "windows");
    if (distro_id_like && distro_id_like_size > 0) distro_id_like[0] = '\0';
}
void platform_get_kernel(char *out, size_t size) { snprintf(out, size, "NT Kernel"); }
void platform_get_host(char *out, size_t size) { snprintf(out, size, "Windows PC"); }
void platform_get_uptime(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_packages(char *out, size_t size) { snprintf(out, size, "N/A"); }
void platform_get_shell(char *out, size_t size) { snprintf(out, size, "cmd/powershell"); }
void platform_get_de(char *out, size_t size) { snprintf(out, size, "Explorer"); }
void platform_get_wm(char *out, size_t size) { snprintf(out, size, "DWM"); }
void platform_get_terminal(char *out, size_t size) { snprintf(out, size, "Windows Terminal"); }
void platform_get_cpu(char *out, size_t size) { snprintf(out, size, "Generic x86 CPU"); }
void platform_get_gpu(char *out, size_t size) { snprintf(out, size, "Generic Display Adapter"); }
void platform_get_memory(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_disk(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_theme(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_icons(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_font(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_battery(char *out, size_t size) { snprintf(out, size, "N/A"); }
void platform_get_network(char *out, size_t size) { snprintf(out, size, "Unknown"); }
void platform_get_locale(char *out, size_t size) { snprintf(out, size, "en_US.UTF-8"); }
void platform_get_swap(char *out, size_t size) { snprintf(out, size, "N/A"); }
void platform_get_display(char *out, size_t size) { snprintf(out, size, "1920x1080"); }
void platform_get_security(char *out, size_t size) { snprintf(out, size, "N/A"); }
void platform_security_audit(void) { printf("Security audit is currently only supported on Linux.\n"); }
void platform_get_packages_intel(char *out, size_t size) { snprintf(out, size, "N/A"); }

#endif

