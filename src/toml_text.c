#include "toml_text.h"

#include "text.h"

#include <stdio.h>
#include <string.h>

static const char *short_escape(unsigned char character) {
    switch (character) {
    case '"':
        return "\\\"";
    case '\\':
        return "\\\\";
    case '\b':
        return "\\b";
    case '\t':
        return "\\t";
    case '\n':
        return "\\n";
    case '\f':
        return "\\f";
    case '\r':
        return "\\r";
    default:
        return NULL;
    }
}

static bool needs_unicode_escape(unsigned char character) {
    return character < 0x20 || character == 0x7F;
}

char *humno_toml_text_quote(const char *text) {
    size_t length = strlen(text);
    char *quoted = memory_allocate(length * 6 + 3);
    size_t used = 0;
    quoted[used++] = '"';
    for (const char *cursor = text; *cursor != '\0'; cursor++) {
        unsigned char character = (unsigned char)*cursor;
        const char *escape = short_escape(character);
        if (escape != NULL) {
            memcpy(quoted + used, escape, 2);
            used += 2;
        } else if (needs_unicode_escape(character)) {
            snprintf(quoted + used, 7, "\\u%04X", character);
            used += 6;
        } else {
            quoted[used++] = (char)character;
        }
    }
    quoted[used++] = '"';
    quoted[used] = '\0';
    return quoted;
}
