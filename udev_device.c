#include "udev_internal.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysmacros.h>
#include <time.h>
#include <unistd.h>

struct udev_device {
    struct udev* udev;
    size_t refcount;

    char* syspath;
    char* devpath;
    char* sysname;
    char* sysnum;
    char* subsystem;
    char* devtype;
    char* driver;
    char* devnode;
    char* action;
    dev_t devnum;
    unsigned long long seqnum;
    unsigned long long usec_initialized;

    struct udev_list properties;
    struct udev_list sysattrs;
    struct udev_list devlinks;
    struct udev_list tags;
    struct udev_list current_tags;

    int uevent_loaded;
    int sysattrs_listed;
    int db_loaded;

    struct udev_device* parent;
    int parent_loaded;
};

static void uevent_cb(const char* key, const char* value, void* userdata) {
    struct udev_device* dev = userdata;

    udev_list_entry_add(&dev->properties, key, value);

    if (strcmp(key, "DEVTYPE") == 0) {
        free(dev->devtype);
        dev->devtype = strdup(value);
    } else if (strcmp(key, "DRIVER") == 0) {
        free(dev->driver);
        dev->driver = strdup(value);
    } else if (strcmp(key, "DEVNAME") == 0) {
        free(dev->devnode);
        if (value[0] == '/') {
            dev->devnode = strdup(value);
        } else {
            char path[PATH_MAX];
            snprintf(path, sizeof(path), "/dev/%s", value);
            dev->devnode = strdup(path);
        }
    } else if (strcmp(key, "MAJOR") == 0) {
        dev->devnum = makedev(atoi(value), minor(dev->devnum));
    } else if (strcmp(key, "MINOR") == 0) {
        dev->devnum = makedev(major(dev->devnum), atoi(value));
    } else if (strcmp(key, "SEQNUM") == 0) {
        dev->seqnum = strtoull(value, NULL, 10);
    }
}

static void ensure_uevent_loaded(struct udev_device* dev) {
    if (dev->uevent_loaded)
        return;
    dev->uevent_loaded = 1;

    udev_sysdep_read_uevent(dev->syspath, uevent_cb, dev);

    // Add well-known properties
    if (dev->devpath)
        udev_list_entry_add(&dev->properties, "DEVPATH", dev->devpath);

    char* subsys = udev_sysdep_get_subsystem(dev->syspath);
    if (subsys) {
        udev_list_entry_add(&dev->properties, "SUBSYSTEM", subsys);
        if (!dev->subsystem)
            dev->subsystem = subsys;
        else
            free(subsys);
    }
}

static void db_cb(char type, const char* value, void* userdata) {
    struct udev_device* dev = userdata;

    switch (type) {
    case 'S': {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "/dev/%s", value);
        udev_list_entry_add(&dev->devlinks, path, NULL);
    } break;
    case 'E': {
        char* eq = strchr(value, '=');
        if (eq) {
            char* key = strndup(value, eq - value);
            udev_list_entry_add(&dev->properties, key, eq + 1);
            free(key);
        }
    } break;
    case 'G':
        udev_list_entry_add(&dev->tags, value, NULL);
        break;
    case 'Q':
        udev_list_entry_add(&dev->current_tags, value, NULL);
        break;
    case 'I':
        dev->usec_initialized = strtoull(value, NULL, 10);
        break;
    default:
        break;
    }
}

static void ensure_db_loaded(struct udev_device* dev) {
    if (dev->db_loaded)
        return;
    dev->db_loaded = 1;

    ensure_uevent_loaded(dev);

    udev_sysdep_read_udev_db(dev->syspath, dev->subsystem, dev->devnum, db_cb, dev);
}

static char* extract_sysnum(const char* sysname) {
    size_t len = strlen(sysname);
    if (len == 0)
        return NULL;

    // Find the trailing numeric portion
    size_t i = len;
    while (i > 0 && isdigit((unsigned char)sysname[i - 1]))
        i--;

    if (i == len)
        return NULL; // No trailing digits

    return strdup(sysname + i);
}

static struct udev_device* device_new(struct udev* udev, char* syspath) {
    struct udev_device* dev = calloc(1, sizeof(*dev));
    if (!dev) {
        free(syspath);
        return NULL;
    }

    dev->udev = udev_ref(udev);
    dev->refcount = 1;
    dev->syspath = syspath;

    // devpath = syspath with "/sys" stripped
    if (strncmp(syspath, "/sys", 4) == 0)
        dev->devpath = strdup(syspath + 4);
    else
        dev->devpath = strdup(syspath);

    // sysname = last component of syspath
    const char* slash = strrchr(syspath, '/');
    dev->sysname = strdup(slash ? slash + 1 : syspath);

    // sysnum = trailing numeric portion of sysname
    dev->sysnum = extract_sysnum(dev->sysname);

    udev_list_init(&dev->properties, 1);
    udev_list_init(&dev->sysattrs, 1);
    udev_list_init(&dev->devlinks, 0);
    udev_list_init(&dev->tags, 0);
    udev_list_init(&dev->current_tags, 0);

    return dev;
}

struct udev_device* udev_device_new_from_syspath(struct udev* udev, const char* syspath) {
    if (!udev || !syspath)
        return NULL;

    char* resolved = udev_sysdep_resolve_syspath(syspath);
    if (!resolved)
        return NULL;

    return device_new(udev, resolved);
}

struct udev_device* udev_device_new_from_devnum(struct udev* udev, char type, dev_t devnum) {
    if (!udev)
        return NULL;

    char* syspath = udev_sysdep_resolve_devnum(type, devnum);
    if (!syspath)
        return NULL;

    return device_new(udev, syspath);
}

struct udev_device* udev_device_new_from_subsystem_sysname(
    struct udev* udev,
    const char* subsystem,
    const char* sysname
) {
    if (!udev || !subsystem || !sysname)
        return NULL;

    char path[PATH_MAX];
    char resolved[PATH_MAX];

    char uevent[PATH_MAX + 8];

    // Try /sys/bus/{subsystem}/devices/{sysname}
    snprintf(path, sizeof(path), "/sys/bus/%s/devices/%s", subsystem, sysname);
    if (realpath(path, resolved)) {
        snprintf(uevent, sizeof(uevent), "%s/uevent", resolved);
        if (access(uevent, F_OK) == 0)
            return device_new(udev, strdup(resolved));
    }

    // Try /sys/class/{subsystem}/{sysname}
    snprintf(path, sizeof(path), "/sys/class/%s/%s", subsystem, sysname);
    if (realpath(path, resolved)) {
        snprintf(uevent, sizeof(uevent), "%s/uevent", resolved);
        if (access(uevent, F_OK) == 0)
            return device_new(udev, strdup(resolved));
    }

    // Try /sys/subsystem/{subsystem}/devices/{sysname}
    snprintf(path, sizeof(path), "/sys/subsystem/%s/devices/%s", subsystem, sysname);
    if (realpath(path, resolved)) {
        snprintf(uevent, sizeof(uevent), "%s/uevent", resolved);
        if (access(uevent, F_OK) == 0)
            return device_new(udev, strdup(resolved));
    }

    return NULL;
}

struct udev_device* udev_device_new_from_device_id(struct udev* udev, const char* id) {
    if (!udev || !id)
        return NULL;

    switch (id[0]) {
    case 'b':
    case 'c': {
        unsigned maj, min;
        if (sscanf(id + 1, "%u:%u", &maj, &min) != 2)
            return NULL;
        return udev_device_new_from_devnum(udev, id[0], makedev(maj, min));
    }
    case 'n': {
        // Network interface by ifindex
        int target_ifindex = atoi(id + 1);
        if (target_ifindex <= 0)
            return NULL;

        DIR* ndir = opendir("/sys/class/net");
        if (!ndir)
            return NULL;

        struct udev_device* result = NULL;
        struct dirent* nde;
        while ((nde = readdir(ndir))) {
            if (nde->d_name[0] == '.')
                continue;
            char ifpath[PATH_MAX];
            snprintf(ifpath, sizeof(ifpath), "/sys/class/net/%s/ifindex", nde->d_name);
            FILE* f = fopen(ifpath, "re");
            if (!f)
                continue;
            int idx = 0;
            if (fscanf(f, "%d", &idx) == 1 && idx == target_ifindex) {
                fclose(f);
                char netpath[PATH_MAX];
                char netresolved[PATH_MAX];
                snprintf(netpath, sizeof(netpath), "/sys/class/net/%s", nde->d_name);
                if (realpath(netpath, netresolved))
                    result = device_new(udev, strdup(netresolved));
                break;
            }
            fclose(f);
        }
        closedir(ndir);
        return result;
    }
    case '+': {
        // +subsystem:sysname
        const char* colon = strchr(id + 1, ':');
        if (!colon)
            return NULL;
        char* subsystem = strndup(id + 1, colon - id - 1);
        const char* sysname = colon + 1;
        struct udev_device* dev = udev_device_new_from_subsystem_sysname(udev, subsystem, sysname);
        free(subsystem);
        return dev;
    }
    default:
        return NULL;
    }
}

struct udev_device* udev_device_new_from_environment(struct udev* udev) {
    if (!udev)
        return NULL;

    const char* devpath = getenv("DEVPATH");
    if (!devpath)
        return NULL;

    char syspath[PATH_MAX];
    snprintf(syspath, sizeof(syspath), "/sys%s", devpath);

    struct udev_device* dev = udev_device_new_from_syspath(udev, syspath);
    if (!dev)
        return NULL;

    // Load action from environment
    const char* action = getenv("ACTION");
    if (action)
        dev->action = strdup(action);

    // Load additional environment variables as properties
    const char* env_keys[] = {
        "SUBSYSTEM",
        "DEVTYPE",
        "DRIVER",
        "DEVNAME",
        "MAJOR",
        "MINOR",
        "SEQNUM",
        "DEVPATH",
        "ACTION",
        "TAGS",
        "USEC_INITIALIZED",
        NULL
    };

    for (int i = 0; env_keys[i]; i++) {
        const char* val = getenv(env_keys[i]);
        if (val)
            udev_list_entry_add(&dev->properties, env_keys[i], val);
    }

    dev->uevent_loaded = 1;
    return dev;
}

struct udev_device* udev_device_ref(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    udev_device->refcount++;
    return udev_device;
}

struct udev_device* udev_device_unref(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;

    udev_device->refcount--;
    if (udev_device->refcount > 0)
        return udev_device;

    if (udev_device->parent)
        udev_device_unref(udev_device->parent);

    free(udev_device->syspath);
    free(udev_device->devpath);
    free(udev_device->sysname);
    free(udev_device->sysnum);
    free(udev_device->subsystem);
    free(udev_device->devtype);
    free(udev_device->driver);
    free(udev_device->devnode);
    free(udev_device->action);

    udev_list_cleanup(&udev_device->properties);
    udev_list_cleanup(&udev_device->sysattrs);
    udev_list_cleanup(&udev_device->devlinks);
    udev_list_cleanup(&udev_device->tags);
    udev_list_cleanup(&udev_device->current_tags);

    udev_unref(udev_device->udev);
    free(udev_device);
    return NULL;
}

struct udev* udev_device_get_udev(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->udev;
}

struct udev_device* udev_device_get_parent(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;

    if (!udev_device->parent_loaded) {
        udev_device->parent_loaded = 1;
        char* parent_syspath = udev_sysdep_get_parent_syspath(udev_device->syspath);
        if (parent_syspath)
            udev_device->parent = device_new(udev_device->udev, parent_syspath);
    }

    return udev_device->parent;
}

struct udev_device* udev_device_get_parent_with_subsystem_devtype(
    struct udev_device* udev_device,
    const char* subsystem,
    const char* devtype
) {
    if (!udev_device || !subsystem)
        return NULL;

    struct udev_device* parent = udev_device_get_parent(udev_device);
    while (parent) {
        const char* parent_subsystem = udev_device_get_subsystem(parent);
        if (parent_subsystem && strcmp(parent_subsystem, subsystem) == 0) {
            if (!devtype)
                return parent;
            const char* parent_devtype = udev_device_get_devtype(parent);
            if (parent_devtype && strcmp(parent_devtype, devtype) == 0)
                return parent;
        }
        parent = udev_device_get_parent(parent);
    }

    return NULL;
}

// --- Public API: Property getters ---

const char* udev_device_get_devpath(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->devpath;
}

const char* udev_device_get_subsystem(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    if (!udev_device->subsystem)
        udev_device->subsystem = udev_sysdep_get_subsystem(udev_device->syspath);
    return udev_device->subsystem;
}

const char* udev_device_get_devtype(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    if (!udev_device->devtype)
        ensure_uevent_loaded(udev_device);
    return udev_device->devtype;
}

const char* udev_device_get_syspath(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->syspath;
}

const char* udev_device_get_sysname(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->sysname;
}

const char* udev_device_get_sysnum(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->sysnum;
}

const char* udev_device_get_devnode(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    if (!udev_device->devnode) {
        ensure_uevent_loaded(udev_device);
        if (!udev_device->devnode)
            udev_device->devnode = udev_sysdep_resolve_devnode(udev_device->syspath);
    }
    return udev_device->devnode;
}

int udev_device_get_is_initialized(struct udev_device* udev_device) {
    if (!udev_device)
        return 0;
    ensure_db_loaded(udev_device);
    return udev_device->usec_initialized > 0 ? 1 : 0;
}

struct udev_list_entry* udev_device_get_devlinks_list_entry(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    ensure_db_loaded(udev_device);
    return udev_list_get_head(&udev_device->devlinks);
}

struct udev_list_entry* udev_device_get_properties_list_entry(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    ensure_uevent_loaded(udev_device);
    ensure_db_loaded(udev_device);
    return udev_list_get_head(&udev_device->properties);
}

struct udev_list_entry* udev_device_get_tags_list_entry(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    ensure_db_loaded(udev_device);
    return udev_list_get_head(&udev_device->tags);
}

struct udev_list_entry* udev_device_get_current_tags_list_entry(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    ensure_db_loaded(udev_device);
    return udev_list_get_head(&udev_device->current_tags);
}

static void sysattr_list_cb(const char* name, void* userdata) {
    struct udev_device* dev = userdata;
    udev_list_entry_add(&dev->sysattrs, name, NULL);
}

struct udev_list_entry* udev_device_get_sysattr_list_entry(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    if (!udev_device->sysattrs_listed) {
        udev_device->sysattrs_listed = 1;
        udev_sysdep_list_sysattrs(udev_device->syspath, sysattr_list_cb, udev_device);
    }
    return udev_list_get_head(&udev_device->sysattrs);
}

const char* udev_device_get_property_value(struct udev_device* udev_device, const char* key) {
    if (!udev_device || !key)
        return NULL;
    ensure_uevent_loaded(udev_device);
    ensure_db_loaded(udev_device);
    struct udev_list_entry* entry = udev_list_entry_get_by_name(udev_list_get_head(&udev_device->properties), key);
    return entry ? udev_list_entry_get_value(entry) : NULL;
}

const char* udev_device_get_driver(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    if (!udev_device->driver) {
        ensure_uevent_loaded(udev_device);
        if (!udev_device->driver)
            udev_device->driver = udev_sysdep_get_driver(udev_device->syspath);
    }
    return udev_device->driver;
}

dev_t udev_device_get_devnum(struct udev_device* udev_device) {
    if (!udev_device)
        return makedev(0, 0);
    ensure_uevent_loaded(udev_device);
    return udev_device->devnum;
}

const char* udev_device_get_action(struct udev_device* udev_device) {
    if (!udev_device)
        return NULL;
    return udev_device->action;
}

unsigned long long int udev_device_get_seqnum(struct udev_device* udev_device) {
    if (!udev_device)
        return 0;
    ensure_uevent_loaded(udev_device);
    return udev_device->seqnum;
}

unsigned long long int udev_device_get_usec_since_initialized(struct udev_device* udev_device) {
    if (!udev_device)
        return 0;
    ensure_db_loaded(udev_device);
    if (udev_device->usec_initialized == 0)
        return 0;

    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) < 0)
        return 0;

    unsigned long long now_usec = (unsigned long long)ts.tv_sec * 1000000ULL + ts.tv_nsec / 1000;
    if (now_usec < udev_device->usec_initialized)
        return 0;

    return now_usec - udev_device->usec_initialized;
}

const char* udev_device_get_sysattr_value(struct udev_device* udev_device, const char* sysattr) {
    if (!udev_device || !sysattr)
        return NULL;

    // Check cache first
    struct udev_list_entry* entry = udev_list_entry_get_by_name(udev_list_get_head(&udev_device->sysattrs), sysattr);
    if (entry && udev_list_entry_get_value(entry))
        return udev_list_entry_get_value(entry);

    // Read from sysfs
    char* value = udev_sysdep_read_sysattr(udev_device->syspath, sysattr);
    if (!value)
        return NULL;

    // Cache the result
    entry = udev_list_entry_add(&udev_device->sysattrs, sysattr, value);
    free(value);

    return entry ? udev_list_entry_get_value(entry) : NULL;
}

int udev_device_set_sysattr_value(struct udev_device* udev_device, const char* sysattr, const char* value) {
    if (!udev_device || !sysattr)
        return -EINVAL;

    if (!value) {
        // NULL value means remove from cache
        // Not really supported in a meaningful way, just return success
        return 0;
    }

    int r = udev_sysdep_write_sysattr(udev_device->syspath, sysattr, value);
    if (r < 0)
        return r;

    // Update cache
    udev_list_entry_add(&udev_device->sysattrs, sysattr, value);
    return 0;
}

int udev_device_has_tag(struct udev_device* udev_device, const char* tag) {
    if (!udev_device || !tag)
        return 0;
    ensure_db_loaded(udev_device);
    return udev_list_entry_get_by_name(udev_list_get_head(&udev_device->tags), tag) != NULL;
}

int udev_device_has_current_tag(struct udev_device* udev_device, const char* tag) {
    if (!udev_device || !tag)
        return 0;
    ensure_db_loaded(udev_device);
    return udev_list_entry_get_by_name(udev_list_get_head(&udev_device->current_tags), tag) != NULL;
}
