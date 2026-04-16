#include "udev_internal.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

int udev_util_encode_string(const char* str, char* str_enc, size_t len) {
    if (!str || !str_enc || len == 0)
        return -1;

    size_t pos = 0;

    for (; *str != '\0'; str++) {
        unsigned char c = (unsigned char)*str;

        if (isalnum(c) || c == '.' || c == '_' || c == '-') {
            if (pos + 1 >= len)
                return -1;
            str_enc[pos++] = c;
        } else {
            if (pos + 4 >= len)
                return -1;
            snprintf(str_enc + pos, len - pos, "\\x%02x", c);
            pos += 4;
        }
    }

    str_enc[pos] = '\0';
    return 0;
}
