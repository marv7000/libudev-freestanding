#include "udev_internal.h"
#include <stdlib.h>
#include <string.h>

void udev_list_init(struct udev_list* list, int unique) {
    list->head = NULL;
    list->tail = NULL;
    list->unique = unique;
}

struct udev_list_entry* udev_list_entry_add(struct udev_list* list, const char* name, const char* value) {
    if (!list || !name)
        return NULL;

    // If unique, check for existing entry with same name
    if (list->unique) {
        struct udev_list_entry* entry = list->head;
        while (entry) {
            if (strcmp(entry->name, name) == 0) {
                // Replace value
                free(entry->value);
                entry->value = value ? strdup(value) : NULL;
                return entry;
            }
            entry = entry->next;
        }
    }

    struct udev_list_entry* entry = calloc(1, sizeof(*entry));
    if (!entry)
        return NULL;

    entry->name = strdup(name);
    if (!entry->name) {
        free(entry);
        return NULL;
    }

    entry->value = value ? strdup(value) : NULL;
    entry->next = NULL;

    if (list->tail) {
        list->tail->next = entry;
    } else {
        list->head = entry;
    }
    list->tail = entry;

    return entry;
}

void udev_list_cleanup(struct udev_list* list) {
    if (!list)
        return;

    struct udev_list_entry* entry = list->head;
    while (entry) {
        struct udev_list_entry* next = entry->next;
        free(entry->name);
        free(entry->value);
        free(entry);
        entry = next;
    }
    list->head = NULL;
    list->tail = NULL;
}

struct udev_list_entry* udev_list_get_head(struct udev_list* list) {
    if (!list)
        return NULL;
    return list->head;
}

struct udev_list_entry* udev_list_entry_get_next(struct udev_list_entry* list_entry) {
    if (!list_entry)
        return NULL;
    return list_entry->next;
}

struct udev_list_entry* udev_list_entry_get_by_name(struct udev_list_entry* list_entry, const char* name) {
    if (!name)
        return NULL;

    struct udev_list_entry* entry;
    udev_list_entry_foreach(entry, list_entry) {
        if (strcmp(entry->name, name) == 0)
            return entry;
    }
    return NULL;
}

const char* udev_list_entry_get_name(struct udev_list_entry* list_entry) {
    if (!list_entry)
        return NULL;
    return list_entry->name;
}

const char* udev_list_entry_get_value(struct udev_list_entry* list_entry) {
    if (!list_entry)
        return NULL;
    return list_entry->value;
}
