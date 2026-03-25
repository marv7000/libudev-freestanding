#include <libudev.h>

struct udev_hwdb {
    // TODO
};

struct udev_hwdb* udev_hwdb_new(struct udev* udev);
struct udev_hwdb* udev_hwdb_ref(struct udev_hwdb* hwdb);
struct udev_hwdb* udev_hwdb_unref(struct udev_hwdb* hwdb);
struct udev_list_entry* udev_hwdb_get_properties_list_entry(
    struct udev_hwdb* hwdb,
    const char* modalias,
    unsigned flags
);
