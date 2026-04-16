#include "udev_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <syslog.h>

struct udev* udev_ref(struct udev* udev) {
    if (udev == NULL)
        return NULL;

    udev->refcount++;
    return udev;
}

struct udev* udev_unref(struct udev* udev) {
    if (udev == NULL)
        return NULL;

    udev->refcount--;
    if (udev->refcount > 0)
        return udev;

    free(udev);
    return NULL;
}

struct udev* udev_new(void) {
    struct udev* udev = calloc(1, sizeof(*udev));

    if (!udev)
        return NULL;

    udev->refcount = 1;
    udev->log_priority = LOG_ERR;
    return udev;
}

void udev_set_log_fn(
    struct udev* udev,
    void (*log_fn)(struct udev*, int, const char*, int, const char*, const char*, va_list)
) {
    if (!udev)
        return;
    udev->log_fn = log_fn;
}

int udev_get_log_priority(struct udev* udev) {
    if (!udev)
        return 0;
    return udev->log_priority;
}

void udev_set_log_priority(struct udev* udev, int priority) {
    if (!udev)
        return;
    udev->log_priority = priority;
}

void* udev_get_userdata(struct udev* udev) {
    if (!udev)
        return NULL;
    return udev->userdata;
}

void udev_set_userdata(struct udev* udev, void* userdata) {
    if (!udev)
        return;
    udev->userdata = userdata;
}
