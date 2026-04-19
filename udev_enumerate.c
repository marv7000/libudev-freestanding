#include "udev_config.h"
#include "udev_internal.h"
#include <fnmatch.h>
#include <stdlib.h>
#include <string.h>

struct udev_enumerate {
    struct udev* udev;
    size_t refcount;

    struct udev_list match_subsystem;
    struct udev_list nomatch_subsystem;
    struct udev_list match_sysattr;
    struct udev_list nomatch_sysattr;
    struct udev_list match_property;
    struct udev_list match_sysname;
    struct udev_list match_tag;

    struct udev_device* match_parent;
    int match_is_initialized;

    struct udev_list results;
};

static int match_sysattr_filter(struct udev_device* dev, struct udev_list* filter) {
    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(filter)) {
        const char* sysattr = udev_list_entry_get_name(entry);
        const char* pattern = udev_list_entry_get_value(entry);
        const char* value = udev_device_get_sysattr_value(dev, sysattr);

        if (!value)
            return 0;
        if (pattern && fnmatch(pattern, value, 0) != 0)
            return 0;
    }
    return 1;
}

static int nomatch_sysattr_filter(struct udev_device* dev, struct udev_list* filter) {
    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(filter)) {
        const char* sysattr = udev_list_entry_get_name(entry);
        const char* pattern = udev_list_entry_get_value(entry);
        const char* value = udev_device_get_sysattr_value(dev, sysattr);

        if (!value)
            continue;
        if (!pattern || fnmatch(pattern, value, 0) == 0)
            return 0; // Matches nomatch filter, so exclude
    }
    return 1;
}

static int match_property_filter(struct udev_device* dev, struct udev_list* filter) {
    struct udev_list_entry* fentry;
    udev_list_entry_foreach(fentry, udev_list_get_head(filter)) {
        const char* key_pattern = udev_list_entry_get_name(fentry);
        const char* val_pattern = udev_list_entry_get_value(fentry);
        int found = 0;

        struct udev_list_entry* pentry;
        udev_list_entry_foreach(pentry, udev_device_get_properties_list_entry(dev)) {
            const char* pkey = udev_list_entry_get_name(pentry);
            const char* pval = udev_list_entry_get_value(pentry);

            if (fnmatch(key_pattern, pkey, 0) != 0)
                continue;
            if (!val_pattern || fnmatch(val_pattern, pval ? pval : "", 0) == 0) {
                found = 1;
                break;
            }
        }

        if (!found)
            return 0;
    }
    return 1;
}

static int match_name_in_list(const char* name, struct udev_list* list) {
    if (!udev_list_get_head(list))
        return 1; // Empty list means match all

    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(list)) {
        if (fnmatch(udev_list_entry_get_name(entry), name, 0) == 0)
            return 1;
    }
    return 0;
}

static int nomatch_name_in_list(const char* name, struct udev_list* list) {
    if (!udev_list_get_head(list))
        return 1; // Empty list means nothing excluded

    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(list)) {
        if (fnmatch(udev_list_entry_get_name(entry), name, 0) == 0)
            return 0;
    }
    return 1;
}

struct enumerate_ctx {
    struct udev_enumerate* enumerate;
    int count;
};

static int device_matches_filters(struct udev_enumerate* e, const char* syspath) {
    // Parent prefix check (cheap, no device creation needed)
    if (e->match_parent) {
        const char* parent_syspath = udev_device_get_syspath(e->match_parent);
        if (parent_syspath && strncmp(syspath, parent_syspath, strlen(parent_syspath)) != 0)
            return 0;
    }

    // Subsystem check (can be done via the registry without full device)
    char* subsystem = udev_config_get_subsystem(syspath);
    if (subsystem) {
        if (!match_name_in_list(subsystem, &e->match_subsystem)) {
            free(subsystem);
            return 0;
        }
        if (!nomatch_name_in_list(subsystem, &e->nomatch_subsystem)) {
            free(subsystem);
            return 0;
        }
    } else if (udev_list_get_head(&e->match_subsystem)) {
        // Has subsystem filter but device has no subsystem
        return 0;
    }
    free(subsystem);

    // Sysname check
    const char* sysname = strrchr(syspath, '/');
    sysname = sysname ? sysname + 1 : syspath;
    if (!match_name_in_list(sysname, &e->match_sysname))
        return 0;

    // Remaining filters need a full device object
    int need_device = udev_list_get_head(&e->match_sysattr) || udev_list_get_head(&e->nomatch_sysattr) ||
        udev_list_get_head(&e->match_property) || udev_list_get_head(&e->match_tag) || e->match_is_initialized;

    if (!need_device)
        return 1;

    struct udev_device* dev = udev_device_new_from_syspath(e->udev, syspath);
    if (!dev)
        return 0;

    int result = 1;

    if (result && !match_sysattr_filter(dev, &e->match_sysattr))
        result = 0;
    if (result && !nomatch_sysattr_filter(dev, &e->nomatch_sysattr))
        result = 0;
    if (result && !match_property_filter(dev, &e->match_property))
        result = 0;

    if (result && udev_list_get_head(&e->match_tag)) {
        struct udev_list_entry* entry;
        udev_list_entry_foreach(entry, udev_list_get_head(&e->match_tag)) {
            if (!udev_device_has_tag(dev, udev_list_entry_get_name(entry))) {
                result = 0;
                break;
            }
        }
    }

    if (result && e->match_is_initialized) {
        if (!udev_device_get_is_initialized(dev))
            result = 0;
    }

    udev_device_unref(dev);
    return result;
}

static void enumerate_cb(const char* syspath, void* userdata) {
    struct udev_enumerate* e = userdata;

    if (device_matches_filters(e, syspath))
        udev_list_entry_add(&e->results, syspath, NULL);
}

static int cmp_list_entry(const void* a, const void* b) {
    const struct udev_list_entry* ea = *(const struct udev_list_entry**)a;
    const struct udev_list_entry* eb = *(const struct udev_list_entry**)b;
    return strcmp(ea->name, eb->name);
}

static void sort_results(struct udev_list* list) {
    // Count entries
    int count = 0;
    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, udev_list_get_head(list)) count++;

    if (count <= 1)
        return;

    // Build array of pointers
    struct udev_list_entry** arr = malloc(count * sizeof(*arr));
    if (!arr)
        return;

    int i = 0;
    udev_list_entry_foreach(entry, udev_list_get_head(list)) arr[i++] = entry;

    qsort(arr, count, sizeof(*arr), cmp_list_entry);

    // Relink
    list->head = arr[0];
    for (i = 0; i < count - 1; i++)
        arr[i]->next = arr[i + 1];
    arr[count - 1]->next = NULL;
    list->tail = arr[count - 1];

    free(arr);
}

struct udev_enumerate* udev_enumerate_new(struct udev* udev) {
    if (!udev)
        return NULL;

    struct udev_enumerate* e = calloc(1, sizeof(*e));
    if (!e)
        return NULL;

    e->udev = udev_ref(udev);
    e->refcount = 1;

    udev_list_init(&e->match_subsystem, 0);
    udev_list_init(&e->nomatch_subsystem, 0);
    udev_list_init(&e->match_sysattr, 0);
    udev_list_init(&e->nomatch_sysattr, 0);
    udev_list_init(&e->match_property, 0);
    udev_list_init(&e->match_sysname, 0);
    udev_list_init(&e->match_tag, 0);
    udev_list_init(&e->results, 0);

    return e;
}

struct udev_enumerate* udev_enumerate_ref(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return NULL;
    udev_enumerate->refcount++;
    return udev_enumerate;
}

struct udev_enumerate* udev_enumerate_unref(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return NULL;

    udev_enumerate->refcount--;
    if (udev_enumerate->refcount > 0)
        return udev_enumerate;

    if (udev_enumerate->match_parent)
        udev_device_unref(udev_enumerate->match_parent);

    udev_list_cleanup(&udev_enumerate->match_subsystem);
    udev_list_cleanup(&udev_enumerate->nomatch_subsystem);
    udev_list_cleanup(&udev_enumerate->match_sysattr);
    udev_list_cleanup(&udev_enumerate->nomatch_sysattr);
    udev_list_cleanup(&udev_enumerate->match_property);
    udev_list_cleanup(&udev_enumerate->match_sysname);
    udev_list_cleanup(&udev_enumerate->match_tag);
    udev_list_cleanup(&udev_enumerate->results);

    udev_unref(udev_enumerate->udev);
    free(udev_enumerate);
    return NULL;
}

struct udev* udev_enumerate_get_udev(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return NULL;
    return udev_enumerate->udev;
}

int udev_enumerate_add_match_subsystem(struct udev_enumerate* udev_enumerate, const char* subsystem) {
    if (!udev_enumerate || !subsystem)
        return -1;
    udev_list_entry_add(&udev_enumerate->match_subsystem, subsystem, NULL);
    return 0;
}

int udev_enumerate_add_nomatch_subsystem(struct udev_enumerate* udev_enumerate, const char* subsystem) {
    if (!udev_enumerate || !subsystem)
        return -1;
    udev_list_entry_add(&udev_enumerate->nomatch_subsystem, subsystem, NULL);
    return 0;
}

int udev_enumerate_add_match_sysattr(struct udev_enumerate* udev_enumerate, const char* sysattr, const char* value) {
    if (!udev_enumerate || !sysattr)
        return -1;
    udev_list_entry_add(&udev_enumerate->match_sysattr, sysattr, value);
    return 0;
}

int udev_enumerate_add_nomatch_sysattr(struct udev_enumerate* udev_enumerate, const char* sysattr, const char* value) {
    if (!udev_enumerate || !sysattr)
        return -1;
    udev_list_entry_add(&udev_enumerate->nomatch_sysattr, sysattr, value);
    return 0;
}

int udev_enumerate_add_match_property(struct udev_enumerate* udev_enumerate, const char* property, const char* value) {
    if (!udev_enumerate || !property)
        return -1;
    udev_list_entry_add(&udev_enumerate->match_property, property, value);
    return 0;
}

int udev_enumerate_add_match_sysname(struct udev_enumerate* udev_enumerate, const char* sysname) {
    if (!udev_enumerate || !sysname)
        return -1;
    udev_list_entry_add(&udev_enumerate->match_sysname, sysname, NULL);
    return 0;
}

int udev_enumerate_add_match_tag(struct udev_enumerate* udev_enumerate, const char* tag) {
    if (!udev_enumerate || !tag)
        return -1;
    udev_list_entry_add(&udev_enumerate->match_tag, tag, NULL);
    return 0;
}

int udev_enumerate_add_match_parent(struct udev_enumerate* udev_enumerate, struct udev_device* parent) {
    if (!udev_enumerate)
        return -1;

    if (udev_enumerate->match_parent)
        udev_device_unref(udev_enumerate->match_parent);

    udev_enumerate->match_parent = parent ? udev_device_ref(parent) : NULL;
    return 0;
}

int udev_enumerate_add_match_is_initialized(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return -1;
    udev_enumerate->match_is_initialized = 1;
    return 0;
}

int udev_enumerate_add_syspath(struct udev_enumerate* udev_enumerate, const char* syspath) {
    if (!udev_enumerate || !syspath)
        return -1;
    udev_list_entry_add(&udev_enumerate->results, syspath, NULL);
    return 0;
}

int udev_enumerate_scan_devices(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return -1;

    udev_list_cleanup(&udev_enumerate->results);
    udev_list_init(&udev_enumerate->results, 0);

    udev_config_enumerate_devices(enumerate_cb, udev_enumerate);
    sort_results(&udev_enumerate->results);

    return 0;
}

int udev_enumerate_scan_subsystems(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return -1;

    udev_list_cleanup(&udev_enumerate->results);
    udev_list_init(&udev_enumerate->results, 0);

    udev_config_enumerate_subsystems(enumerate_cb, udev_enumerate);
    sort_results(&udev_enumerate->results);

    return 0;
}

struct udev_list_entry* udev_enumerate_get_list_entry(struct udev_enumerate* udev_enumerate) {
    if (!udev_enumerate)
        return NULL;
    return udev_list_get_head(&udev_enumerate->results);
}
