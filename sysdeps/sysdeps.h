#ifndef _LIBUDEV_SYSDEPS_H_
#define _LIBUDEV_SYSDEPS_H_

#include <sys/types.h>

// Validate and canonicalize a syspath.
// Returns heap-allocated canonical syspath, or NULL on failure.
char* udev_sysdep_resolve_syspath(const char* syspath);

// Read the uevent file for a device at the given syspath.
// Calls cb(key, value, userdata) for each KEY=VALUE line.
// Returns 0 on success, negative errno on failure.
typedef void (*udev_sysdep_uevent_cb)(const char* key, const char* value, void* userdata);
int udev_sysdep_read_uevent(const char* syspath, udev_sysdep_uevent_cb cb, void* userdata);

// Get the subsystem for a device (e.g. "block", "net").
// Returns heap-allocated string, or NULL.
char* udev_sysdep_get_subsystem(const char* syspath);

// Get the driver for a device.
// Returns heap-allocated string, or NULL.
char* udev_sysdep_get_driver(const char* syspath);

// Read a sysattr value. Returns heap-allocated string with trailing
// whitespace stripped, or NULL on failure.
char* udev_sysdep_read_sysattr(const char* syspath, const char* sysattr);

// Write a sysattr value.
// Returns 0 on success, negative errno on failure.
int udev_sysdep_write_sysattr(const char* syspath, const char* sysattr, const char* value);

// List sysattr names for a device.
// Calls cb(name, userdata) for each attribute.
// Returns 0 on success, negative errno on failure.
typedef void (*udev_sysdep_sysattr_list_cb)(const char* name, void* userdata);
int udev_sysdep_list_sysattrs(const char* syspath, udev_sysdep_sysattr_list_cb cb, void* userdata);

// Resolve a device number to its syspath.
// type is 'b' for block, 'c' for char.
// Returns heap-allocated syspath, or NULL.
char* udev_sysdep_resolve_devnum(char type, dev_t devnum);

// Get the /dev node path for a device.
// Returns heap-allocated path, or NULL.
char* udev_sysdep_resolve_devnode(const char* syspath);

// Get the parent device's syspath.
// Returns heap-allocated syspath, or NULL if at root.
char* udev_sysdep_get_parent_syspath(const char* syspath);

// Enumerate all device syspaths.
// Calls cb(syspath, userdata) for each device found.
// Returns 0 on success, negative errno on failure.
typedef void (*udev_sysdep_enumerate_cb)(const char* syspath, void* userdata);
int udev_sysdep_enumerate_devices(udev_sysdep_enumerate_cb cb, void* userdata);

// Enumerate subsystem syspaths.
// Calls cb(syspath, userdata) for each subsystem found.
// Returns 0 on success, negative errno on failure.
int udev_sysdep_enumerate_subsystems(udev_sysdep_enumerate_cb cb, void* userdata);

// Read udev database entry for a device.
// type: 'S' symlink, 'E' env/property, 'G' tag, 'Q' current tag,
//       'I' initialized usec, 'V' db version.
// Returns 0 on success, negative errno on failure.
typedef void (*udev_sysdep_udevdb_cb)(char type, const char* value, void* userdata);
int udev_sysdep_read_udev_db(
    const char* syspath,
    const char* subsystem,
    dev_t devnum,
    udev_sysdep_udevdb_cb cb,
    void* userdata
);

// Monitor interface — opaque handle, not necessarily backed by an fd.
struct udev_sysdep_monitor;
struct udev_sysdep_monitor* udev_sysdep_monitor_new(void);
void udev_sysdep_monitor_free(struct udev_sysdep_monitor* mon);
int udev_sysdep_monitor_enable(struct udev_sysdep_monitor* mon);
int udev_sysdep_monitor_get_fd(struct udev_sysdep_monitor* mon);
int udev_sysdep_monitor_set_buf_size(struct udev_sysdep_monitor* mon, int size);

// Receive a uevent from the monitor.
// Sets *action, *devpath, *subsystem to heap-allocated strings (caller frees).
// Calls cb(key, value, userdata) for each property.
// Returns 0 on success, negative errno on failure.
typedef void (*udev_sysdep_monitor_cb)(const char* key, const char* value, void* userdata);
int udev_sysdep_monitor_receive(
    struct udev_sysdep_monitor* mon,
    char** action,
    char** devpath,
    char** subsystem,
    udev_sysdep_monitor_cb cb,
    void* userdata
);

// Queue interface — opaque handle for event queue readiness signaling.
struct udev_sysdep_queue;
struct udev_sysdep_queue* udev_sysdep_queue_new(void);
void udev_sysdep_queue_free(struct udev_sysdep_queue* queue);
int udev_sysdep_queue_get_fd(struct udev_sysdep_queue* queue);
int udev_sysdep_queue_flush(struct udev_sysdep_queue* queue);

// Hardware database (hwdb) interface.
struct udev_sysdep_hwdb;
struct udev_sysdep_hwdb* udev_sysdep_hwdb_open(void);
void udev_sysdep_hwdb_close(struct udev_sysdep_hwdb* hwdb);

typedef void (*udev_sysdep_hwdb_cb)(const char* key, const char* value, void* userdata);
int udev_sysdep_hwdb_lookup(
    struct udev_sysdep_hwdb* hwdb,
    const char* modalias,
    udev_sysdep_hwdb_cb cb,
    void* userdata
);

#endif
