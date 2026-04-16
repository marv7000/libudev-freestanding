#include "udev_internal.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct udev_monitor {
    struct udev* udev;
    size_t refcount;
    struct udev_sysdep_monitor* sysdep;

    struct udev_list filter_subsystem; // name=subsystem, value=devtype (or NULL)
    struct udev_list filter_tag;
};

struct monitor_dev_ctx {
    struct udev_list properties;
};

static void monitor_prop_cb(const char* key, const char* value, void* userdata) {
    struct monitor_dev_ctx* ctx = userdata;
    udev_list_entry_add(&ctx->properties, key, value);
}

static int passes_subsystem_filter(struct udev_monitor* mon, const char* subsystem, const char* devtype) {
    if (!udev_list_get_head(&mon->filter_subsystem))
        return 1; // No filter, pass all

    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(&mon->filter_subsystem)) {
        const char* filter_sub = udev_list_entry_get_name(entry);
        const char* filter_devtype = udev_list_entry_get_value(entry);

        if (!subsystem || strcmp(filter_sub, subsystem) != 0)
            continue;

        if (!filter_devtype)
            return 1;

        if (devtype && strcmp(filter_devtype, devtype) == 0)
            return 1;
    }

    return 0;
}

struct udev_monitor* udev_monitor_new_from_netlink(struct udev* udev, const char* name) {
    if (!udev || !name)
        return NULL;

    // Both "udev" and "kernel" are valid; without a daemon, both use kernel events
    if (strcmp(name, "udev") != 0 && strcmp(name, "kernel") != 0)
        return NULL;

    struct udev_sysdep_monitor* sysdep = udev_sysdep_monitor_new();
    if (!sysdep)
        return NULL;

    struct udev_monitor* mon = calloc(1, sizeof(*mon));
    if (!mon) {
        udev_sysdep_monitor_free(sysdep);
        return NULL;
    }

    mon->udev = udev_ref(udev);
    mon->refcount = 1;
    mon->sysdep = sysdep;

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

    udev_sysdep_monitor_free(udev_monitor->sysdep);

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
    return udev_sysdep_monitor_enable(udev_monitor->sysdep);
}

int udev_monitor_set_receive_buffer_size(struct udev_monitor* udev_monitor, int size) {
    if (!udev_monitor)
        return -1;
    return udev_sysdep_monitor_set_buf_size(udev_monitor->sysdep, size);
}

int udev_monitor_get_fd(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return -1;
    return udev_sysdep_monitor_get_fd(udev_monitor->sysdep);
}

struct udev_device* udev_monitor_receive_device(struct udev_monitor* udev_monitor) {
    if (!udev_monitor)
        return NULL;

    char* action = NULL;
    char* devpath = NULL;
    char* subsystem = NULL;
    struct monitor_dev_ctx ctx = {0};
    udev_list_init(&ctx.properties, 1);

    int r = udev_sysdep_monitor_receive(udev_monitor->sysdep, &action, &devpath, &subsystem, monitor_prop_cb, &ctx);
    if (r < 0) {
        udev_list_cleanup(&ctx.properties);
        return NULL;
    }

    // Apply subsystem/devtype filter
    const char* devtype = NULL;
    struct udev_list_entry* dt_entry = udev_list_entry_get_by_name(udev_list_get_head(&ctx.properties), "DEVTYPE");
    if (dt_entry)
        devtype = udev_list_entry_get_value(dt_entry);

    if (!passes_subsystem_filter(udev_monitor, subsystem, devtype)) {
        free(action);
        free(devpath);
        free(subsystem);
        udev_list_cleanup(&ctx.properties);
        return NULL;
    }

    // Build syspath from devpath
    char syspath[PATH_MAX];
    snprintf(syspath, sizeof(syspath), "/sys%s", devpath);

    struct udev_device* dev = udev_device_new_from_syspath(udev_monitor->udev, syspath);

    free(devpath);
    free(subsystem);
    udev_list_cleanup(&ctx.properties);

    if (!dev) {
        free(action);
        return NULL;
    }

    free(action);
    return dev;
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
    // Filtering is done in userspace; no kernel-side BPF filter needed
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
