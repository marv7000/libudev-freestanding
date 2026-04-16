#ifndef _LIBUDEV_INTERNAL_H_
#define _LIBUDEV_INTERNAL_H_

#include <libudev.h>
#include <stddef.h>

struct udev_list_entry {
    struct udev_list_entry* next;
    char* name;
    char* value;
};

struct udev_list {
    struct udev_list_entry* head;
    struct udev_list_entry* tail;
    int unique;
};

void udev_list_init(struct udev_list* list, int unique);
struct udev_list_entry* udev_list_entry_add(struct udev_list* list, const char* name, const char* value);
void udev_list_cleanup(struct udev_list* list);
struct udev_list_entry* udev_list_get_head(struct udev_list* list);

struct udev {
    size_t refcount;
    void* userdata;
    int log_priority;
    void (*log_fn)(struct udev*, int, const char*, int, const char*, const char*, va_list);
};

#include "sysdeps/sysdeps.h"

#endif
