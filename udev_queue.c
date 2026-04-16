#include "udev_internal.h"
#include <stdlib.h>

struct udev_queue {
    struct udev* udev;
    size_t refcount;
    struct udev_sysdep_queue* sysdep;
};

struct udev_queue* udev_queue_new(struct udev* udev) {
    if (!udev)
        return NULL;

    struct udev_queue* queue = calloc(1, sizeof(*queue));
    if (!queue)
        return NULL;

    queue->udev = udev_ref(udev);
    queue->refcount = 1;

    return queue;
}

struct udev_queue* udev_queue_ref(struct udev_queue* udev_queue) {
    if (!udev_queue)
        return NULL;
    udev_queue->refcount++;
    return udev_queue;
}

struct udev_queue* udev_queue_unref(struct udev_queue* udev_queue) {
    if (!udev_queue)
        return NULL;

    udev_queue->refcount--;
    if (udev_queue->refcount > 0)
        return udev_queue;

    udev_sysdep_queue_free(udev_queue->sysdep);
    udev_unref(udev_queue->udev);
    free(udev_queue);
    return NULL;
}

struct udev* udev_queue_get_udev(struct udev_queue* udev_queue) {
    if (!udev_queue)
        return NULL;
    return udev_queue->udev;
}

// No daemon, so udev is not "active"
int udev_queue_get_udev_is_active(struct udev_queue* udev_queue) {
    (void)udev_queue;
    return 0;
}

// No daemon queue, always empty
int udev_queue_get_queue_is_empty(struct udev_queue* udev_queue) {
    (void)udev_queue;
    return 1;
}

int udev_queue_get_fd(struct udev_queue* udev_queue) {
    if (!udev_queue)
        return -1;

    if (!udev_queue->sysdep)
        udev_queue->sysdep = udev_sysdep_queue_new();

    if (!udev_queue->sysdep)
        return -1;

    return udev_sysdep_queue_get_fd(udev_queue->sysdep);
}

int udev_queue_flush(struct udev_queue* udev_queue) {
    if (!udev_queue || !udev_queue->sysdep)
        return 0;
    return udev_sysdep_queue_flush(udev_queue->sysdep);
}

// Deprecated functions

unsigned long long int udev_queue_get_kernel_seqnum(struct udev_queue* udev_queue) {
    (void)udev_queue;
    return 0;
}

unsigned long long int udev_queue_get_udev_seqnum(struct udev_queue* udev_queue) {
    (void)udev_queue;
    return 0;
}

int udev_queue_get_seqnum_is_finished(struct udev_queue* udev_queue, unsigned long long int seqnum) {
    (void)udev_queue;
    (void)seqnum;
    return 1;
}

int udev_queue_get_seqnum_sequence_is_finished(
    struct udev_queue* udev_queue,
    unsigned long long int start,
    unsigned long long int end
) {
    (void)udev_queue;
    (void)start;
    (void)end;
    return 1;
}

struct udev_list_entry* udev_queue_get_queued_list_entry(struct udev_queue* udev_queue) {
    (void)udev_queue;
    return NULL;
}
