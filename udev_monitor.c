#define _GNU_SOURCE
#include "udev_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct udev_monitor {
    struct udev* udev;
    size_t refcount;
    int read_fd;
    int write_fd;

    struct udev_list filter_subsystem; // name=subsystem, value=devtype (or NULL)
    struct udev_list filter_tag;
};

struct udev_monitor* udev_monitor_new_from_netlink(struct udev* udev, const char* name) {
    if (!udev || !name)
        return NULL;

    if (strcmp(name, "udev") != 0 && strcmp(name, "kernel") != 0)
        return NULL;

    int fds[2];
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0)
        return NULL;

    struct udev_monitor* mon = calloc(1, sizeof(*mon));
    if (!mon) {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }

    mon->udev = udev_ref(udev);
    mon->refcount = 1;
    mon->read_fd = fds[0];
    mon->write_fd = fds[1];

    udev_list_init(&mon->filter_subsystem, 0);
    udev_list_init(&mon->filter_tag, 0);

    return mon;
}

struct udev_monitor* udev_monitor_ref(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return NULL;
    udev_monitor->refcount++;
    return udev_monitor;
}

struct udev_monitor* udev_monitor_unref(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return NULL;

    udev_monitor->refcount--;
    if (udev_monitor->refcount > 0)
        return udev_monitor;

    if (udev_monitor->read_fd >= 0)
        close(udev_monitor->read_fd);
    if (udev_monitor->write_fd >= 0)
        close(udev_monitor->write_fd);

    udev_list_cleanup(&udev_monitor->filter_subsystem);
    udev_list_cleanup(&udev_monitor->filter_tag);

    udev_unref(udev_monitor->udev);
    free(udev_monitor);
    return NULL;
}

struct udev* udev_monitor_get_udev(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return NULL;
    return udev_monitor->udev;
}

int udev_monitor_enable_receiving(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return -1;
    return 0;
}

int udev_monitor_set_receive_buffer_size(struct udev_monitor* udev_monitor, int size) {
    if (!udev_monitor)
        return -1;
    (void)size;
    return 0;
}

int udev_monitor_get_fd(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return -1;
    return udev_monitor->read_fd;
}

struct udev_device* udev_monitor_receive_device(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return NULL;
    // No events ever arrive on the inert pipe.
    errno = EAGAIN;
    return NULL;
}

int udev_monitor_filter_add_match_subsystem_devtype(
    struct udev_monitor* udev_monitor,
    const char* subsystem,
    const char* devtype
) {
    if (!udev_monitor || !subsystem)
        return -1;
    udev_list_entry_add(&udev_monitor->filter_subsystem, subsystem, devtype);
    return 0;
}

int udev_monitor_filter_add_match_tag(struct udev_monitor* udev_monitor, const char* tag) {
    if (!udev_monitor || !tag)
        return -1;
    udev_list_entry_add(&udev_monitor->filter_tag, tag, NULL);
    return 0;
}

int udev_monitor_filter_update(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return -1;
    return 0;
}

int udev_monitor_filter_remove(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return -1;
    udev_list_cleanup(&udev_monitor->filter_subsystem);
    udev_list_cleanup(&udev_monitor->filter_tag);
    udev_list_init(&udev_monitor->filter_subsystem, 0);
    udev_list_init(&udev_monitor->filter_tag, 0);
    return 0;
}
