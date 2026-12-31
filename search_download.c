/* search_download.c - busca no Archive.org e download com retomada (libcurl) */
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "search_download.h"

sd_progress_t g_sd_progress;

#define SD_UA        "WinLoaderPS5/1.0"
#define SD_MAX_JSON  (8u * 1024u * 1024u)
#define SD_RETRIES   5

typedef struct {
    char  *data;
    size_t len;
    size_t cap;
} membuf_t;

typedef struct {
    time_t      t0;
    curl_off_t  start;
} xfer_t;

static size_t mem_cb(char *ptr, size_t size, size_t nmemb, void *ud) {
    membuf_t *m = ud;
    size_t n = size * nmemb;

    if (m->len + n + 1 > m->cap) {
        size_t ncap = m->cap ? m->cap : 4096;
        while (ncap < m->len + n + 1) ncap *= 2;
        if (ncap > SD_MAX_JSON) return 0;
        char *p = realloc(m->data, ncap);
        if (!p) return 0;
        m->data = p;
        m->cap = ncap;
    }
    memcpy(m->data + m->len, ptr, n);
    m->len += n;
    m->data[m->len] = '\0';
    return n;
}

static int http_get(const char *url, membuf_t *out) {
    CURL *c = curl_easy_init();
    if (!c) return -1;

    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_cb);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, out);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(c, CURLOPT_USERAGENT, SD_UA);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);

    CURLcode rc = curl_easy_perform(c);
    curl_easy_cleanup(c);
    return (rc == CURLE_OK) ? 0 : -1;
}

/* Extrai o valor de string da chave "key" no JSON (parser mínimo) */
static const char *json_value(const char *from, const char *key,
                              char *out, size_t outsz) {
    char pat[64];
    const char *p;
    size_t i = 0;

    if (!from) return NULL;
    snprintf(pat, sizeof pat, "\"%s\"", key);
    p = strstr(from, pat);
    if (!p) return NULL;
    p += strlen(pat);
    while (*p == ':' || *p == ' ') p++;
    if (*p != '"') return NULL;
    p++;

    while (*p && *p != '"' && i + 1 < outsz) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
    return p;
}

static int find_iso_name(const char *json, char *name, size_t nsz) {
    const char *p = json;
    char tmp[512];

    while ((p = json_value(p, "name", tmp, sizeof tmp)) != NULL) {
        size_t l = strlen(tmp);
        if (l > 4 && strcasecmp(tmp + l - 4, ".iso") == 0) {
            snprintf(name, nsz, "%s", tmp);
            return 0;
        }
    }
    return -1;
}

int sd_find_iso_url(const char *query, char *url, size_t url_size,
                    char *ident, size_t ident_size, sd_log_fn log) {
    char search[1024];
    char id[256];
    membuf_t res = {0};
    int found = -1;
    CURL *c = curl_easy_init();

    if (!c) return -1;
    char *qenc = curl_easy_escape(c, query, 0);
    if (!qenc) {
        curl_easy_cleanup(c);
        return -1;
    }
    snprintf(search, sizeof search,
             "https://archive.org/advancedsearch.php?q=%s&fl[]=identifier"
             "&rows=5&sort[]=publicdate+desc&output=json", qenc);
    curl_free(qenc);
    curl_easy_cleanup(c);

    log("Consultando Archive.org...");
    if (http_get(search, &res) != 0 || !res.data) {
        free(res.data);
        log("Falha na busca do Archive.org");
        return -1;
    }

    const char *p = res.data;
    while ((p = json_value(p, "identifier", id, sizeof id)) != NULL) {
        char meta_url[512], fname[512];
        membuf_t meta = {0};

        snprintf(meta_url, sizeof meta_url, "https://archive.org/metadata/%s", id);
        if (http_get(meta_url, &meta) == 0 && meta.data &&
            find_iso_name(meta.data, fname, sizeof fname) == 0) {
            CURL *e = curl_easy_init();
            char *fenc = e ? curl_easy_escape(e, fname, 0) : NULL;
            if (fenc) {
                snprintf(url, url_size, "https://archive.org/download/%s/%s", id, fenc);
                snprintf(ident, ident_size, "%s", id);
                found = 0;
                curl_free(fenc);
            }
            if (e) curl_easy_cleanup(e);
        }
        free(meta.data);
        if (found == 0) break;
    }

    free(res.data);
    if (found != 0) log("Nenhum arquivo .iso encontrado nos resultados");
    return found;
}

static int xferinfo_cb(void *ud, curl_off_t dltotal, curl_off_t dlnow,
                       curl_off_t ultotal, curl_off_t ulnow) {
    xfer_t *x = ud;
    double secs  = difftime(time(NULL), x->t0);
    double done  = (double)(x->start + dlnow);
    double total = (double)(x->start + dltotal);
    (void)ultotal;
    (void)ulnow;

    g_sd_progress.downloaded_mb = done / 1048576.0;
    g_sd_progress.total_mb      = total / 1048576.0;
    g_sd_progress.percent       = (total > 0.0) ? done * 100.0 / total : 0.0;
    g_sd_progress.speed_mbps    = (secs > 0.0) ? ((double)dlnow / 1048576.0) / secs : 0.0;

    return g_sd_progress.cancel ? 1 : 0;
}

int sd_download(const char *url, const char *dest, sd_log_fn log) {
    int ok = -1;

    g_sd_progress.cancel  = 0;
    g_sd_progress.active  = 1;
    g_sd_progress.percent = 0.0;

    for (int attempt = 1; attempt <= SD_RETRIES && !g_sd_progress.cancel; attempt++) {
        struct stat st;
        curl_off_t start = (stat(dest, &st) == 0) ? (curl_off_t)st.st_size : 0;
        FILE *f = fopen(dest, start > 0 ? "ab" : "wb");
        if (!f) {
            log("Erro: nao foi possivel abrir o arquivo de destino");
            break;
        }

        CURL *c = curl_easy_init();
        if (!c) {
            fclose(f);
            break;
        }

        xfer_t x = { time(NULL), start };
        curl_easy_setopt(c, CURLOPT_URL, url);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, f);
        curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, start);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
        curl_easy_setopt(c, CURLOPT_USERAGENT, SD_UA);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1024L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, xferinfo_cb);
        curl_easy_setopt(c, CURLOPT_XFERINFODATA, &x);

        CURLcode rc = curl_easy_perform(c);
        long http = 0;
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
        curl_easy_cleanup(c);
        fclose(f);

        if (rc == CURLE_OK || http == 416) {   /* 416 = já estava completo */
            ok = 0;
            break;
        }
        if (rc == CURLE_RANGE_ERROR) {         /* servidor não aceita retomada */
            remove(dest);
        }
        if (g_sd_progress.cancel) {
            log("Download cancelado pelo usuario");
            break;
        }
        log("Conexao instavel; tentando retomar...");
        sleep(3);
    }

    g_sd_progress.active = 0;
    if (ok == 0) {
        g_sd_progress.percent = 100.0;
        log("Download concluido");
    } else {
        log("Download falhou");
    }
    return ok;
}

int sd_download_iso(const char *query, const char *dest, sd_log_fn log) {
    char url[1024];
    char ident[256];

    if (sd_find_iso_url(query, url, sizeof url, ident, sizeof ident, log) != 0)
        return -1;

    snprintf(g_sd_progress.status, sizeof g_sd_progress.status, "ISO: %s", ident);
    return sd_download(url, dest, log);
}

static int fetch_one(const char *url, const char *dest, sd_log_fn log) {
    struct stat st;

    if (strcmp(url, SD_PLACEHOLDER) == 0) {
        if (stat(dest, &st) == 0) return 0;   /* já colocado manualmente */
        log("Configure a URL em search_download.h (arquivo ausente)");
        return -1;
    }
    if (sd_download(url, dest, log) != 0) return -1;
    chmod(dest, 0777);
    return 0;
}

int sd_fetch_runtime(const char *base, sd_log_fn log) {
    char dst[512];

    snprintf(dst, sizeof dst, "%s/bin/qemu-system-x86_64", base);
    if (fetch_one(SD_QEMU_SYSTEM_URL, dst, log) != 0) return -1;

    snprintf(dst, sizeof dst, "%s/bin/qemu-img", base);
    if (fetch_one(SD_QEMU_IMG_URL, dst, log) != 0) return -1;

    snprintf(dst, sizeof dst, "%s/firmware/OVMF.fd", base);
    if (fetch_one(SD_OVMF_URL, dst, log) != 0) return -1;

    return 0;
}
