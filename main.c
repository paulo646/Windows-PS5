/* main.c - Loop principal do WinLoaderPS5 */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#include "search_download.h"
#include "vm_manager.h"

#define LOG_LINES 10
#define LOG_WIDTH 160

typedef enum {
    BTN_NONE = 0,
    BTN_X    = 1 << 0,   /* Confirmar / Iniciar */
    BTN_TRI  = 1 << 1,   /* Alternar Tiny11 <-> Windows 7 Lite */
    BTN_CIRC = 1 << 2    /* Sair (ou cancelar download, se estiver ocupado) */
} btn_t;

typedef enum { PROFILE_TINY11 = 0, PROFILE_WIN7LITE = 1 } profile_t;

/* Consultas usadas na busca do Archive.org */
static const char *profile_query(profile_t p) {
    return (p == PROFILE_TINY11) ? "tiny11 windows 11" : "windows 7 lite";
}

static const char *profile_name(profile_t p) {
    return (p == PROFILE_TINY11) ? "Tiny11 (Win11)" : "Windows 7 Lite";
}

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_log[LOG_LINES][LOG_WIDTH];
static int  g_log_count = 0;
static char g_base[256] = "";
static profile_t g_profile = PROFILE_TINY11;
static volatile int g_busy = 0;

static void log_add(const char *msg) {
    pthread_mutex_lock(&g_lock);
    snprintf(g_log[g_log_count % LOG_LINES], LOG_WIDTH, "%s", msg);
    g_log_count++;
    pthread_mutex_unlock(&g_lock);
}

/* Entrada do DualSense.
 * No PS5 real: substitua este corpo pela leitura via libScePad do SDK e
 * devolva apenas os botões recém-pressionados (borda de subida). */
static btn_t pad_read(void) {
#ifdef PS5_BUILD
    return BTN_NONE; /* TODO: implementar com libScePad */
#else
    /* Teste no PC: x = X, t = Triângulo, c = Círculo */
    int ch = getchar();
    if (ch == 'x') return BTN_X;
    if (ch == 't') return BTN_TRI;
    if (ch == 'c') return BTN_CIRC;
    return BTN_NONE;
#endif
}

static void ui_draw(void) {
    char bar[31];
    int filled = (int)(g_sd_progress.percent / 100.0 * 30.0);
    struct rusage ru;
    long rss_mb = 0;

    if (filled < 0) filled = 0;
    if (filled > 30) filled = 30;
    memset(bar, '#', (size_t)filled);
    memset(bar + filled, '-', (size_t)(30 - filled));
    bar[30] = '\0';

    if (getrusage(RUSAGE_SELF, &ru) == 0) rss_mb = (long)(ru.ru_maxrss / 1024);

    printf("\033[2J\033[H");
    printf("=== WinLoaderPS5 ===\n");
    printf("Perfil : %s\n", profile_name(g_profile));
    printf("Pasta  : %s\n", g_base);
    printf("[X] Iniciar  [Tri] Trocar perfil  [O] Sair/cancelar\n\n");
    printf("[%s] %5.1f%%\n", bar, g_sd_progress.percent);
    printf("Baixado : %.1f / %.1f MB\n", g_sd_progress.downloaded_mb, g_sd_progress.total_mb);
    printf("Velocid.: %.2f MB/s\n", g_sd_progress.speed_mbps);
    printf("Memoria : pico de %ld MB (RSS do processo)\n", rss_mb);
    printf("Status  : %s\n\n", g_sd_progress.status);
    printf("--- Log ---\n");

    pthread_mutex_lock(&g_lock);
    int start = (g_log_count > LOG_LINES) ? g_log_count - LOG_LINES : 0;
    for (int i = start; i < g_log_count; i++)
        printf("%s\n", g_log[i % LOG_LINES]);
    pthread_mutex_unlock(&g_lock);

    fflush(stdout);
}

static void *worker(void *arg) {
    char iso[512];
    (void)arg;

    snprintf(iso, sizeof iso, "%s/windows.iso", g_base);

    if (vm_prepare_dirs(g_base, log_add) != 0) goto fim;

    log_add("Baixando QEMU e OVMF...");
    if (sd_fetch_runtime(g_base, log_add) != 0) goto fim;

    log_add("Baixando ISO...");
    if (sd_download_iso(profile_query(g_profile), iso, log_add) != 0) goto fim;

    if (vm_create_disk(g_base, log_add) != 0) goto fim;

    log_add("Iniciando QEMU (8 GB, 4 vCPU)...");
    vm_launch(g_base, log_add);
    log_add("QEMU finalizado.");

fim:
    g_sd_progress.active = 0;
    g_busy = 0;
    return NULL;
}

int main(void) {
    int running = 1;

    vm_select_base(g_base, sizeof g_base);
    log_add("Armazenamento selecionado.");

    while (running) {
        btn_t b = pad_read();

        if (b & BTN_CIRC) {
            if (g_busy) {
                g_sd_progress.cancel = 1;
                log_add("Cancelando download...");
            } else {
                running = 0;
            }
        }

        if ((b & BTN_TRI) && !g_busy) {
            g_profile = (g_profile == PROFILE_TINY11) ? PROFILE_WIN7LITE : PROFILE_TINY11;
            log_add("Perfil alterado.");
        }

        if ((b & BTN_X) && !g_busy) {
            pthread_t th;
            g_busy = 1;
            if (pthread_create(&th, NULL, worker, NULL) == 0) {
                pthread_detach(th);
            } else {
                g_busy = 0;
                log_add("Falha ao criar thread.");
            }
        }

        ui_draw();
        usleep(100000);
    }

    return 0;
}
