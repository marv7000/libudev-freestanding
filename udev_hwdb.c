#include "udev_internal.h"
#include <stdlib.h>

struct udev_hwdb {
    struct udev* udev;
    size_t refcount;
    struct udev_list properties;
};

struct udev_hwdb* udev_hwdb_new(struct udev* udev) {
    if (!udev)
        return NULL;

    struct udev_hwdb* hwdb = calloc(1, sizeof(*hwdb));
    if (!hwdb)
        return NULL;

    hwdb->udev = udev_ref(udev);
    hwdb->refcount = 1;
    udev_list_init(&hwdb->properties, 1);

    return hwdb;
}

struct udev_hwdb* udev_hwdb_ref(struct udev_hwdb* hwdb) {
    if (!hwdb)
        return NULL;
    hwdb->refcount++;
    return hwdb;
}

struct udev_hwdb* udev_hwdb_unref(struct udev_hwdb* hwdb) {
    if (!hwdb)
        return NULL;

    hwdb->refcount--;
    if (hwdb->refcount > 0)
        return hwdb;

    udev_list_cleanup(&hwdb->properties);
    udev_unref(hwdb->udev);
    free(hwdb);
    return NULL;
}

struct udev_list_entry* udev_hwdb_get_properties_list_entry(
    struct udev_hwdb* hwdb,
    const char* modalias,
    unsigned flags
) {
    if (!hwdb || !modalias)
        return NULL;

    (void)flags;
    return NULL;
}
