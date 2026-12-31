#ifndef VM_MANAGER_H
#define VM_MANAGER_H

#include <stddef.h>

typedef void (*vm_log_fn)(const char *msg);

/* Usa /mnt/usb0/win_vm se o USB existir; senão /data/win_vm */
int vm_select_base(char *out, size_t outsz);

/* Cria base, bin, firmware e logs com 0777 */
int vm_prepare_dirs(const char *base, vm_log_fn log);

/* Cria hdd.qcow2 de 30 GB se ainda não existir */
int vm_create_disk(const char *base, vm_log_fn log);

/* Inicia o QEMU (8 GB RAM, 4 vCPU, e1000, USB kbd/mouse, tela cheia) */
int vm_launch(const char *base, vm_log_fn log);

#endif
