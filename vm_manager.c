/* vm_manager.c - disco qcow2 e execução do QEMU */
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "vm_manager.h"

extern char **environ;

static int is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

static int mkdir_777(const char *p) {
    if (mkdir(p, 0777) != 0 && errno != EEXIST) return -1;
    if (chmod(p, 0777) != 0) return -1;   /* contorna o umask */
    return 0;
}

int vm_select_base(char *out, size_t outsz) {
    if (is_dir("/mnt/usb0"))
        snprintf(out, outsz, "/mnt/usb0/win_vm");
    else
        snprintf(out, outsz, "/data/win_vm");
    return 0;
}

int vm_prepare_dirs(const char *base, vm_log_fn log) {
    static const char *subs[] = { "", "/bin", "/firmware", "/logs" };
    char p[512];

    for (size_t i = 0; i < sizeof subs / sizeof subs[0]; i++) {
        snprintf(p, sizeof p, "%s%s", base, subs[i]);
        if (mkdir_777(p) != 0) {
            log("Erro ao criar pasta (verifique permissoes)");
            return -1;
        }
    }
    log("Pastas prontas (0777)");
    return 0;
}

static int run_cmd(char *const argv[], vm_log_fn log) {
    pid_t pid;
    int status = 0;

    if (posix_spawn(&pid, argv[0], NULL, NULL, argv, environ) != 0) {
        log("posix_spawn falhou (binario ausente?)");
        return -1;
    }
    if (waitpid(pid, &status, 0) < 0) return -1;
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0) return 0;

    log("Processo terminou com erro");
    return -1;
}

int vm_create_disk(const char *base, vm_log_fn log) {
    char disk[512], img[512];

    snprintf(disk, sizeof disk, "%s/hdd.qcow2", base);
    snprintf(img,  sizeof img,  "%s/bin/qemu-img", base);

    if (exists(disk)) {
        log("hdd.qcow2 ja existe; reutilizando");
        return 0;
    }
    if (!exists(img)) {
        log("qemu-img nao encontrado");
        return -1;
    }

    log("Criando hdd.qcow2 de 30 GB...");
    char *argv[] = { img, "create", "-f", "qcow2", disk, "30G", NULL };
    return run_cmd(argv, log);
}

int vm_launch(const char *base, vm_log_fn log) {
    char qemu[512], disk[512], iso[512], fw[512], drv[600];
    char *argv[48];
    int n = 0;

    snprintf(qemu, sizeof qemu, "%s/bin/qemu-system-x86_64", base);
    snprintf(disk, sizeof disk, "%s/hdd.qcow2", base);
    snprintf(iso,  sizeof iso,  "%s/windows.iso", base);
    snprintf(fw,   sizeof fw,   "%s/firmware/OVMF.fd", base);
    snprintf(drv,  sizeof drv,  "file=%s,format=qcow2,if=virtio", disk);

    if (!exists(qemu)) { log("qemu-system-x86_64 nao encontrado"); return -1; }
    if (!exists(fw))   { log("OVMF.fd nao encontrado"); return -1; }

    argv[n++] = qemu;
    argv[n++] = "-machine";  argv[n++] = "q35";
    argv[n++] = "-cpu";      argv[n++] = "max";
    argv[n++] = "-m";        argv[n++] = "8192";
    argv[n++] = "-smp";      argv[n++] = "4";
    argv[n++] = "-bios";     argv[n++] = fw;
    argv[n++] = "-drive";    argv[n++] = drv;

    if (exists(iso)) {           /* instalação: CD primeiro, depois disco */
        argv[n++] = "-cdrom";
        argv[n++] = iso;
        argv[n++] = "-boot";
        argv[n++] = "order=dc";
    }

    argv[n++] = "-nic";      argv[n++] = "user,model=e1000";
    argv[n++] = "-device";   argv[n++] = "qemu-xhci";
    argv[n++] = "-device";   argv[n++] = "usb-kbd";
    argv[n++] = "-device";   argv[n++] = "usb-mouse";
    argv[n++] = "-display";  argv[n++] = "sdl";
    argv[n++] = "-full-screen";
    argv[n]   = NULL;

    log("Executando QEMU...");
    return run_cmd(argv, log);
}
