#ifndef SEARCH_DOWNLOAD_H
#define SEARCH_DOWNLOAD_H

#include <stddef.h>

/* Configure aqui as URLs dos binários QEMU (FreeBSD/PS5) e do OVMF.fd.
 * Se deixar SD_PLACEHOLDER e já colocar os arquivos na pasta, o programa os usa. */
#define SD_PLACEHOLDER      "CHANGE_ME"
#define SD_QEMU_SYSTEM_URL  SD_PLACEHOLDER
#define SD_QEMU_IMG_URL     SD_PLACEHOLDER
#define SD_OVMF_URL         SD_PLACEHOLDER

typedef struct {
    volatile int    active;
    volatile int    cancel;
    volatile double percent;
    volatile double speed_mbps;
    volatile double downloaded_mb;
    volatile double total_mb;
    char status[128];
} sd_progress_t;

extern sd_progress_t g_sd_progress;

typedef void (*sd_log_fn)(const char *msg);

/* Consulta archive.org/advancedsearch.php e acha o .iso no metadata do item */
int sd_find_iso_url(const char *query, char *url, size_t url_size,
                    char *ident, size_t ident_size, sd_log_fn log);

/* Baixa com retomada (CURLOPT_RESUME_FROM_LARGE) e novas tentativas */
int sd_download(const char *url, const char *dest, sd_log_fn log);

/* Busca + download do ISO, salvo em dest (ex.: .../windows.iso) */
int sd_download_iso(const char *query, const char *dest, sd_log_fn log);

/* Baixa qemu-system-x86_64, qemu-img e OVMF.fd para a pasta base; chmod 0777 */
int sd_fetch_runtime(const char *base, sd_log_fn log);

#endif
