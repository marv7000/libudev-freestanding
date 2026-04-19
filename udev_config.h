#ifndef _LIBUDEV_CONFIG_H_
#define _LIBUDEV_CONFIG_H_

#include <sys/types.h>

typedef void (*udev_config_kv_cb)(const char* key, const char* value, void* userdata);
typedef void (*udev_config_name_cb)(const char* name, void* userdata);
typedef void (*udev_config_path_cb)(const char* syspath, void* userdata);

// Idempotent. Scans the config directory on first call.
void udev_config_init(void);

// Lookups. All returned strings are heap-allocated; caller frees.
char* udev_config_resolve_syspath(const char* syspath);
char* udev_config_probe_device(const char* subsystem, const char* sysname);
char* udev_config_resolve_devnum(char type, dev_t devnum);

// Per-device accessors. Return strdup'd values or NULL.
char* udev_config_get_subsystem(const char* syspath);
char* udev_config_get_driver(const char* syspath);
char* udev_config_get_devnode(const char* syspath);
char* udev_config_get_parent_syspath(const char* syspath);

// Iterate KEY=VALUE properties of a device (everything that was in the file
// except ATTR{} entries and the parent directive). Returns 0 on success,
// negative errno on failure.
int udev_config_read_uevent(const char* syspath, udev_config_kv_cb cb, void* userdata);

// Sysattrs.
char* udev_config_read_sysattr(const char* syspath, const char* sysattr);
int udev_config_list_sysattrs(const char* syspath, udev_config_name_cb cb, void* userdata);

// Enumeration.
int udev_config_enumerate_devices(udev_config_path_cb cb, void* userdata);
int udev_config_enumerate_subsystems(udev_config_path_cb cb, void* userdata);

// Lookup network device by ifindex (reads the "ifindex" sysattr of net devices).
// Returns the syspath as strdup'd string, or NULL.
char* udev_config_lookup_net_ifindex(int ifindex);

#endif
