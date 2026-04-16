#include "sysdeps.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/netlink.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

static char* read_symlink_basename(const char* syspath, const char* name) {
    char path[PATH_MAX];
    char target[PATH_MAX];
    ssize_t len;

    snprintf(path, sizeof(path), "%s/%s", syspath, name);
    len = readlink(path, target, sizeof(target) - 1);
    if (len < 0)
        return NULL;
    target[len] = '\0';

    char* base = strrchr(target, '/');
    return strdup(base ? base + 1 : target);
}

static char* read_file_contents(const char* path, size_t max_size) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return NULL;

    char* buf = malloc(max_size + 1);
    if (!buf) {
        close(fd);
        return NULL;
    }

    ssize_t total = 0;
    while ((size_t)total < max_size) {
        ssize_t n = read(fd, buf + total, max_size - total);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            free(buf);
            close(fd);
            return NULL;
        }
        if (n == 0)
            break;
        total += n;
    }
    close(fd);

    // Reject binary content
    for (ssize_t i = 0; i < total; i++) {
        if (buf[i] == '\0') {
            free(buf);
            return NULL;
        }
    }

    // Strip trailing whitespace
    while (total > 0 && (buf[total - 1] == '\n' || buf[total - 1] == '\r' || buf[total - 1] == ' '))
        total--;

    buf[total] = '\0';
    return buf;
}

static int path_has_uevent(const char* path) {
    char uevent[PATH_MAX];
    snprintf(uevent, sizeof(uevent), "%s/uevent", path);
    return access(uevent, F_OK) == 0;
}

char* udev_sysdep_resolve_syspath(const char* syspath) {
    if (!syspath)
        return NULL;

    // Must start with /sys/
    if (strncmp(syspath, "/sys/", 5) != 0)
        return NULL;

    char resolved[PATH_MAX];
    if (!realpath(syspath, resolved))
        return NULL;

    // Resolved path must still be under /sys/
    if (strncmp(resolved, "/sys/", 5) != 0)
        return NULL;

    // Must have a uevent file (i.e., it's a real device)
    if (!path_has_uevent(resolved))
        return NULL;

    return strdup(resolved);
}

int udev_sysdep_read_uevent(const char* syspath, udev_sysdep_uevent_cb cb, void* userdata) {
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/uevent", syspath);

    FILE* f = fopen(path, "re");
    if (!f)
        return -errno;

    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        // Strip newline
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n')
            line[len - 1] = '\0';

        char* eq = strchr(line, '=');
        if (!eq)
            continue;

        *eq = '\0';
        cb(line, eq + 1, userdata);
    }

    fclose(f);
    return 0;
}

char* udev_sysdep_get_subsystem(const char* syspath) {
    return read_symlink_basename(syspath, "subsystem");
}

char* udev_sysdep_get_driver(const char* syspath) {
    return read_symlink_basename(syspath, "driver");
}

char* udev_sysdep_read_sysattr(const char* syspath, const char* sysattr) {
    if (!syspath || !sysattr)
        return NULL;

    // Reject attributes with path separators
    if (strchr(sysattr, '/'))
        return NULL;

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", syspath, sysattr);

    // Only read regular files or symlinks to regular files
    struct stat st;
    if (stat(path, &st) < 0)
        return NULL;
    if (!S_ISREG(st.st_mode))
        return NULL;

    return read_file_contents(path, 4096);
}

int udev_sysdep_write_sysattr(const char* syspath, const char* sysattr, const char* value) {
    if (!syspath || !sysattr || !value)
        return -EINVAL;

    if (strchr(sysattr, '/'))
        return -EINVAL;

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/%s", syspath, sysattr);

    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -errno;

    size_t len = strlen(value);
    ssize_t written = write(fd, value, len);
    close(fd);

    if (written < 0)
        return -errno;
    if ((size_t)written != len)
        return -EIO;

    return 0;
}

int udev_sysdep_list_sysattrs(const char* syspath, udev_sysdep_sysattr_list_cb cb, void* userdata) {
    DIR* dir = opendir(syspath);
    if (!dir)
        return -errno;

    struct dirent* de;
    while ((de = readdir(dir))) {
        if (de->d_name[0] == '.')
            continue;

        // Skip uevent - it's not a useful sysattr
        if (strcmp(de->d_name, "uevent") == 0)
            continue;

        // Skip directories (but allow symlinks)
        if (de->d_type == DT_DIR)
            continue;

        // For unknown types or symlinks, stat to check
        if (de->d_type == DT_UNKNOWN || de->d_type == DT_LNK) {
            char path[PATH_MAX];
            struct stat st;
            snprintf(path, sizeof(path), "%s/%s", syspath, de->d_name);
            if (stat(path, &st) < 0)
                continue;
            if (S_ISDIR(st.st_mode))
                continue;
        }

        cb(de->d_name, userdata);
    }

    closedir(dir);
    return 0;
}

char* udev_sysdep_resolve_devnum(char type, dev_t devnum) {
    char path[PATH_MAX];
    char resolved[PATH_MAX];

    snprintf(path, sizeof(path), "/sys/dev/%s/%u:%u", type == 'b' ? "block" : "char", major(devnum), minor(devnum));

    if (!realpath(path, resolved))
        return NULL;

    return strdup(resolved);
}

char* udev_sysdep_resolve_devnode(const char* syspath) {
    char* result = NULL;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/uevent", syspath);

    FILE* f = fopen(path, "re");
    if (!f)
        return NULL;

    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n')
            line[len - 1] = '\0';

        if (strncmp(line, "DEVNAME=", 8) == 0) {
            const char* devname = line + 8;
            if (devname[0] == '/') {
                result = strdup(devname);
            } else {
                char devpath[PATH_MAX];
                snprintf(devpath, sizeof(devpath), "/dev/%s", devname);
                result = strdup(devpath);
            }
            break;
        }
    }

    fclose(f);
    return result;
}

char* udev_sysdep_get_parent_syspath(const char* syspath) {
    if (!syspath)
        return NULL;

    // Must be under /sys/devices/ for parent resolution
    if (strncmp(syspath, "/sys/devices/", 13) != 0)
        return NULL;

    char* parent = strdup(syspath);
    if (!parent)
        return NULL;

    while (1) {
        char* slash = strrchr(parent, '/');
        if (!slash || slash == parent) {
            free(parent);
            return NULL;
        }

        *slash = '\0';

        // Stop at /sys/devices
        if (strcmp(parent, "/sys/devices") == 0) {
            free(parent);
            return NULL;
        }

        // Check if this is a valid device (has uevent)
        if (path_has_uevent(parent))
            return parent;
    }
}

static void enumerate_devices_recursive(const char* dirpath, udev_sysdep_enumerate_cb cb, void* userdata) {
    printf("enumerate_devices_recursive(%s, %p, %p)\n", dirpath, cb, userdata);

    DIR* dir = opendir(dirpath);
    if (!dir)
        return;

    struct dirent* de;
    while ((de = readdir(dir))) {
        if (de->d_name[0] == '.')
            continue;

        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/%s", dirpath, de->d_name);

        struct stat st;
        if (lstat(path, &st) < 0)
            continue;

        // Only recurse into real directories, never follow symlinks
        // (sysfs symlinks create cycles between /sys/devices and /sys/bus etc.)
        if (!S_ISDIR(st.st_mode))
            continue;

        if (path_has_uevent(path))
            cb(path, userdata);

        enumerate_devices_recursive(path, cb, userdata);
    }

    closedir(dir);
}

int udev_sysdep_enumerate_devices(udev_sysdep_enumerate_cb cb, void* userdata) {
    enumerate_devices_recursive("/sys/devices", cb, userdata);
    return 0;
}

int udev_sysdep_enumerate_subsystems(udev_sysdep_enumerate_cb cb, void* userdata) {
    const char* paths[] = {"/sys/bus", "/sys/class", NULL};

    for (int i = 0; paths[i]; i++) {
        DIR* dir = opendir(paths[i]);
        if (!dir)
            continue;

        struct dirent* de;
        while ((de = readdir(dir))) {
            if (de->d_name[0] == '.')
                continue;

            char path[PATH_MAX];
            char resolved[PATH_MAX];
            snprintf(path, sizeof(path), "%s/%s", paths[i], de->d_name);

            if (!realpath(path, resolved))
                continue;

            cb(resolved, userdata);
        }
        closedir(dir);
    }

    return 0;
}

int udev_sysdep_read_udev_db(
    const char* syspath,
    const char* subsystem,
    dev_t devnum,
    udev_sysdep_udevdb_cb cb,
    void* userdata
) {
    char path[PATH_MAX];

    if (devnum > 0) {
        // Determine block vs char from subsystem or by checking /sys/dev
        char type = 'c';
        if (subsystem && strcmp(subsystem, "block") == 0)
            type = 'b';

        // Also check if the device directory exists under /sys/dev/block
        char check[PATH_MAX];
        snprintf(check, sizeof(check), "/sys/dev/block/%u:%u", major(devnum), minor(devnum));
        if (access(check, F_OK) == 0)
            type = 'b';

        snprintf(path, sizeof(path), "/run/udev/data/%c%u:%u", type, major(devnum), minor(devnum));
    } else if (subsystem) {
        // Extract sysname from syspath
        const char* sysname = strrchr(syspath, '/');
        if (!sysname)
            return -EINVAL;
        sysname++;
        snprintf(path, sizeof(path), "/run/udev/data/+%s:%s", subsystem, sysname);
    } else {
        return -EINVAL;
    }

    FILE* f = fopen(path, "re");
    if (!f)
        return -errno;

    char line[4096];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\n')
            line[len - 1] = '\0';

        if (len < 2 || line[1] != ':')
            continue;

        cb(line[0], line + 2, userdata);
    }

    fclose(f);
    return 0;
}

// --- Monitor ---

struct udev_sysdep_monitor {
    int fd;
};

struct udev_sysdep_monitor* udev_sysdep_monitor_new(void) {
    int fd = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    if (fd < 0)
        return NULL;

    struct udev_sysdep_monitor* mon = calloc(1, sizeof(*mon));
    if (!mon) {
        close(fd);
        return NULL;
    }
    mon->fd = fd;
    return mon;
}

void udev_sysdep_monitor_free(struct udev_sysdep_monitor* mon) {
    if (!mon)
        return;
    if (mon->fd >= 0)
        close(mon->fd);
    free(mon);
}

int udev_sysdep_monitor_enable(struct udev_sysdep_monitor* mon) {
    if (!mon)
        return -EINVAL;

    struct sockaddr_nl addr = {
        .nl_family = AF_NETLINK,
        .nl_groups = 1, // KOBJECT_UEVENT multicast group
    };

    if (bind(mon->fd, (struct sockaddr*)&addr, sizeof(addr)) < 0)
        return -errno;

    return 0;
}

int udev_sysdep_monitor_get_fd(struct udev_sysdep_monitor* mon) {
    if (!mon)
        return -EINVAL;
    return mon->fd;
}

int udev_sysdep_monitor_set_buf_size(struct udev_sysdep_monitor* mon, int size) {
    if (!mon)
        return -EINVAL;
    if (setsockopt(mon->fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof(size)) < 0)
        return -errno;
    return 0;
}

int udev_sysdep_monitor_receive(
    struct udev_sysdep_monitor* mon,
    char** action,
    char** devpath,
    char** subsystem,
    udev_sysdep_monitor_cb cb,
    void* userdata
) {
    if (!mon)
        return -EINVAL;

    char buf[8192];
    ssize_t len = recv(mon->fd, buf, sizeof(buf) - 1, 0);
    if (len < 0)
        return -errno;
    if (len == 0)
        return -EIO;

    buf[len] = '\0';

    *action = NULL;
    *devpath = NULL;
    *subsystem = NULL;

    // Skip the header (first NUL-terminated string: "ACTION@DEVPATH")
    const char* header = buf;
    size_t header_len = strlen(header);

    // Parse header: ACTION@DEVPATH
    const char* at = strchr(header, '@');
    if (at) {
        *action = strndup(header, at - header);
        *devpath = strdup(at + 1);
    }

    // Parse KEY=VALUE pairs after header
    const char* pos = header + header_len + 1;
    const char* end = buf + len;

    while (pos < end) {
        size_t entry_len = strlen(pos);
        if (entry_len == 0) {
            pos++;
            continue;
        }

        const char* eq = strchr(pos, '=');
        if (eq) {
            char* key = strndup(pos, eq - pos);
            const char* value = eq + 1;

            if (strcmp(key, "ACTION") == 0 && !*action)
                *action = strdup(value);
            else if (strcmp(key, "DEVPATH") == 0 && !*devpath)
                *devpath = strdup(value);
            else if (strcmp(key, "SUBSYSTEM") == 0)
                *subsystem = strdup(value);

            cb(key, value, userdata);
            free(key);
        }

        pos += entry_len + 1;
    }

    if (!*action || !*devpath) {
        free(*action);
        free(*devpath);
        free(*subsystem);
        *action = NULL;
        *devpath = NULL;
        *subsystem = NULL;
        return -EINVAL;
    }

    return 0;
}

// --- Queue ---

#include <sys/eventfd.h>

struct udev_sysdep_queue {
    int fd;
};

struct udev_sysdep_queue* udev_sysdep_queue_new(void) {
    // Create an eventfd that is immediately ready (signaled with 1)
    int fd = eventfd(1, EFD_CLOEXEC | EFD_NONBLOCK);
    if (fd < 0)
        return NULL;

    struct udev_sysdep_queue* queue = calloc(1, sizeof(*queue));
    if (!queue) {
        close(fd);
        return NULL;
    }
    queue->fd = fd;
    return queue;
}

void udev_sysdep_queue_free(struct udev_sysdep_queue* queue) {
    if (!queue)
        return;
    if (queue->fd >= 0)
        close(queue->fd);
    free(queue);
}

int udev_sysdep_queue_get_fd(struct udev_sysdep_queue* queue) {
    if (!queue)
        return -EINVAL;
    return queue->fd;
}

int udev_sysdep_queue_flush(struct udev_sysdep_queue* queue) {
    if (!queue || queue->fd < 0)
        return 0;

    uint64_t val;
    read(queue->fd, &val, sizeof(val));

    val = 1;
    write(queue->fd, &val, sizeof(val));

    return 0;
}

struct hwdb_header {
    char signature[8]; // "KSLPHHRH"
    uint64_t tool_version;
    uint64_t file_size;
    uint64_t header_size;
    uint64_t node_size;
    uint64_t child_entry_size;
    uint64_t value_entry_size;
    uint64_t strings_len;
    uint64_t nodes_len;
};

struct hwdb_trie_node {
    uint64_t prefix_off;
    uint8_t children_count;
    uint8_t padding[3];
    uint32_t values_count;
};

struct hwdb_trie_child {
    uint8_t c;
    uint8_t padding[7];
    uint64_t child_off;
};

struct hwdb_trie_value {
    uint64_t key_off;
    uint64_t value_off;
};

struct udev_sysdep_hwdb {
    void* map;
    size_t map_size;
    const struct hwdb_header* header;
};

struct udev_sysdep_hwdb* udev_sysdep_hwdb_open(void) {
    static const char* hwdb_paths[] = {
        "/etc/udev/hwdb.bin",
        "/usr/lib/udev/hwdb.bin",
        "/lib/udev/hwdb.bin",
        NULL,
    };

    int fd = -1;
    for (int i = 0; hwdb_paths[i]; i++) {
        fd = open(hwdb_paths[i], O_RDONLY | O_CLOEXEC);
        if (fd >= 0)
            break;
    }
    if (fd < 0)
        return NULL;

    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size < (off_t)sizeof(struct hwdb_header)) {
        close(fd);
        return NULL;
    }

    void* map = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED)
        return NULL;

    const struct hwdb_header* hdr = map;
    if (memcmp(hdr->signature, "KSLPHHRH", 8) != 0) {
        munmap(map, st.st_size);
        return NULL;
    }

    struct udev_sysdep_hwdb* hwdb = calloc(1, sizeof(*hwdb));
    if (!hwdb) {
        munmap(map, st.st_size);
        return NULL;
    }

    hwdb->map = map;
    hwdb->map_size = st.st_size;
    hwdb->header = hdr;

    return hwdb;
}

void udev_sysdep_hwdb_close(struct udev_sysdep_hwdb* hwdb) {
    if (!hwdb)
        return;
    if (hwdb->map)
        munmap(hwdb->map, hwdb->map_size);
    free(hwdb);
}

static const char* hwdb_string(const struct udev_sysdep_hwdb* hwdb, uint64_t off) {
    if (off >= hwdb->map_size)
        return "";
    return (const char*)hwdb->map + off;
}

static const struct hwdb_trie_node* hwdb_node(const struct udev_sysdep_hwdb* hwdb, uint64_t off) {
    if (off + sizeof(struct hwdb_trie_node) > hwdb->map_size)
        return NULL;
    return (const struct hwdb_trie_node*)((const char*)hwdb->map + off);
}

static void hwdb_collect_values(
    const struct udev_sysdep_hwdb* hwdb,
    const struct hwdb_trie_node* node,
    udev_sysdep_hwdb_cb cb,
    void* userdata
) {
    if (!node)
        return;

    const struct hwdb_trie_value* values =
        (const struct hwdb_trie_value*)((const char*)node + sizeof(*node) +
                                        node->children_count * sizeof(struct hwdb_trie_child));

    for (uint32_t i = 0; i < node->values_count; i++) {
        const char* key = hwdb_string(hwdb, values[i].key_off);
        const char* value = hwdb_string(hwdb, values[i].value_off);
        cb(key, value, userdata);
    }
}

static void hwdb_search(
    const struct udev_sysdep_hwdb* hwdb,
    const struct hwdb_trie_node* node,
    const char* search,
    size_t search_pos,
    udev_sysdep_hwdb_cb cb,
    void* userdata
) {
    if (!node)
        return;

    // Match prefix of this node
    const char* prefix = hwdb_string(hwdb, node->prefix_off);
    size_t prefix_len = strlen(prefix);

    for (size_t i = 0; i < prefix_len; i++) {
        if (search[search_pos] == '\0') {
            // Search string exhausted before prefix matched
            return;
        }
        if (search[search_pos] != prefix[i])
            return;
        search_pos++;
    }

    // Collect values at this node (prefix match)
    hwdb_collect_values(hwdb, node, cb, userdata);

    // If search string is exhausted, we're done
    if (search[search_pos] == '\0')
        return;

    // Find matching child
    const struct hwdb_trie_child* children = (const struct hwdb_trie_child*)((const char*)node + sizeof(*node));

    for (uint8_t i = 0; i < node->children_count; i++) {
        if ((char)children[i].c == search[search_pos]) {
            const struct hwdb_trie_node* child = hwdb_node(hwdb, children[i].child_off);
            hwdb_search(hwdb, child, search, search_pos + 1, cb, userdata);
            break;
        }
        if (children[i].c == '*') {
            // Wildcard: try all remaining positions
            const struct hwdb_trie_node* child = hwdb_node(hwdb, children[i].child_off);
            for (size_t j = search_pos; search[j] != '\0'; j++) {
                hwdb_search(hwdb, child, search, j, cb, userdata);
            }
            hwdb_search(hwdb, child, search, strlen(search), cb, userdata);
        }
    }
}

int udev_sysdep_hwdb_lookup(
    struct udev_sysdep_hwdb* hwdb,
    const char* modalias,
    udev_sysdep_hwdb_cb cb,
    void* userdata
) {
    if (!hwdb || !modalias)
        return -EINVAL;

    // Root node is right after the header
    const struct hwdb_trie_node* root = hwdb_node(hwdb, hwdb->header->header_size);
    hwdb_search(hwdb, root, modalias, 0, cb, userdata);

    return 0;
}
