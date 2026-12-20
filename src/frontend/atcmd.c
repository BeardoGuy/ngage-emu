/* ngage-emu: talking to a GSM modem with AT commands (see atcmd.h). */
#include "atcmd.h"

#include <stdio.h>
#include <string.h>

#define LINE_MAX_LEN 256

static int same_text(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;
        char y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) {
            return 0;
        }
    }
    return *a == *b;
}

static int starts_with(const char *s, const char *prefix)
{
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

/* A final result code: 1 OK, 0 an error, -1 not final. */
static int final_result(const char *line)
{
    static const char *const errors[] = { "ERROR", "NO CARRIER", "BUSY", "NO ANSWER", "NO DIALTONE" };
    size_t i;
    if (!strcmp(line, "OK")) {
        return 1;
    }
    if (starts_with(line, "+CME ERROR") || starts_with(line, "+CMS ERROR")) {
        return 0;
    }
    for (i = 0; i < sizeof errors / sizeof errors[0]; i++) {
        if (!strcmp(line, errors[i])) {
            return 0;
        }
    }
    return -1;
}

static void append_line(char *text, int cap, const char *line)
{
    size_t n;
    if (!text || cap <= 0) {
        return;
    }
    n = strlen(text);
    if (n && n + 1 < (size_t)cap) {
        text[n++] = '\n';
        text[n] = 0;
    }
    if (n + 1 < (size_t)cap) {
        snprintf(text + n, (size_t)cap - n, "%s", line);
    }
}

/* Reads and drops whatever the modem sent before a command (unsolicited
 * result codes, a late answer). */
static int drain(const NgAtLink *l)
{
    char buf[64];
    int i, n;
    for (i = 0; i < 64; i++) {
        n = l->read(l->ctx, buf, (int)sizeof buf, 0);
        if (n < 0) {
            return 0;
        }
        if (!n) {
            break;
        }
    }
    return 1;
}

int ng_at_command(const NgAtLink *l, const char *cmd, char *text, int cap, int timeout_ms)
{
    char line[LINE_MAX_LEN], buf[64], out[LINE_MAX_LEN + 1];
    int len = 0, n, i, r;
    size_t cmd_len = strlen(cmd);

    if (text && cap > 0) {
        text[0] = 0;
    }
    if (cmd_len >= LINE_MAX_LEN || !drain(l)) {
        return NG_AT_IO;
    }
    memcpy(out, cmd, cmd_len);
    out[cmd_len] = '\r';
    if (l->write(l->ctx, out, (int)cmd_len + 1) != (int)cmd_len + 1) {
        return NG_AT_IO;
    }
    for (;;) {
        n = l->read(l->ctx, buf, (int)sizeof buf, timeout_ms);
        if (n < 0) {
            return NG_AT_IO;
        }
        if (!n) {
            return NG_AT_TIMEOUT;
        }
        for (i = 0; i < n; i++) {
            char c = buf[i];
            if (c != '\r' && c != '\n') {
                if (len < LINE_MAX_LEN - 1) {
                    line[len++] = c;
                }
                continue;
            }
            if (!len) {
                continue;
            }
            line[len] = 0;
            len = 0;
            if (same_text(line, cmd)) {
                continue; /* the echo */
            }
            r = final_result(line);
            if (r == 1) {
                return NG_AT_OK;
            }
            if (r == 0) {
                if (text && cap > 0) {
                    snprintf(text, (size_t)cap, "%s", line);
                }
                return NG_AT_ERROR;
            }
            append_line(text, cap, line);
        }
    }
}

int ng_at_sync(const NgAtLink *l, int tries, int timeout_ms)
{
    int i, r;
    for (i = 0; i < tries; i++) {
        r = ng_at_command(l, "AT", NULL, 0, timeout_ms);
        if (r == NG_AT_OK) {
            return 1;
        }
        if (r == NG_AT_IO) {
            return 0;
        }
    }
    return 0;
}

int ng_at_parse_imei(const char *text, char out[NG_IMEI_DIGITS + 1])
{
    const char *p = text;
    while (p && *p) {
        const char *end = strchr(p, '\n');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        char digits[NG_IMEI_DIGITS + 1], err[96];
        size_t i, k = 0;
        int ok = 1;
        const char *s = p, *e = p + n;
        if (n >= 6 && starts_with(s, "+CGSN:")) {
            s += 6;
        } else if (n >= 5 && starts_with(s, "+GSN:")) {
            s += 5;
        }
        while (s < e && (*s == ' ' || *s == '"')) {
            s++;
        }
        while (e > s && (e[-1] == ' ' || e[-1] == '"')) {
            e--;
        }
        for (i = 0; s + i < e; i++) {
            if (s[i] < '0' || s[i] > '9' || k == NG_IMEI_DIGITS) {
                ok = 0;
                break;
            }
            digits[k++] = s[i];
        }
        digits[k] = 0;
        if (ok && k == NG_IMEI_DIGITS && ng_imei_parse(digits, out, err, (int)sizeof err)) {
            return 1;
        }
        p = end ? end + 1 : NULL;
    }
    return 0;
}

/* The first information line of an identification command, trimmed and
 * without a "+CGMx:" before it (which some modules add) or the SIM800's
 * "Revision:". */
static void ask_id(const NgAtLink *l, const char *cmd, char out[NG_AT_ID_LEN])
{
    char text[256];
    const char *s;
    size_t n;
    out[0] = 0;
    if (ng_at_command(l, cmd, text, (int)sizeof text, 1000) != NG_AT_OK) {
        return;
    }
    s = text;
    if (starts_with(s, cmd + 2) && s[strlen(cmd + 2)] == ':') {
        s += strlen(cmd + 2) + 1;
    }
    while (*s == ' ') {
        s++;
    }
    if (starts_with(s, "Revision:")) {
        s += 9;
    }
    while (*s == ' ') {
        s++;
    }
    n = strcspn(s, "\n");
    while (n && s[n - 1] == ' ') {
        n--;
    }
    if (n >= NG_AT_ID_LEN) {
        n = NG_AT_ID_LEN - 1;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

int ng_at_identify(const NgAtLink *l, NgModemInfo *info, char *err, int errlen)
{
    char text[256];
    int r;
    memset(info, 0, sizeof *info);
    /* Echo off, for this session only (no AT&W): fewer bytes to skip. */
    if (ng_at_command(l, "ATE0", NULL, 0, 1000) == NG_AT_IO) {
        snprintf(err, (size_t)errlen, "the serial link failed");
        return 0;
    }
    ask_id(l, "AT+CGMI", info->manufacturer);
    ask_id(l, "AT+CGMM", info->model);
    ask_id(l, "AT+CGMR", info->revision);
    r = ng_at_command(l, "AT+CGSN", text, (int)sizeof text, 2000);
    if (r == NG_AT_OK && ng_at_parse_imei(text, info->imei)) {
        return 1;
    }
    /* V.250's +GSN, for modules without 27.007's +CGSN. */
    r = ng_at_command(l, "AT+GSN", text, (int)sizeof text, 2000);
    if (r == NG_AT_OK && ng_at_parse_imei(text, info->imei)) {
        return 1;
    }
    if (r == NG_AT_IO) {
        snprintf(err, (size_t)errlen, "the serial link failed");
    } else if (r == NG_AT_OK) {
        snprintf(err, (size_t)errlen, "it gave no valid IMEI (\"%.40s\")", text);
    } else {
        snprintf(err, (size_t)errlen, "it does not give its IMEI (AT+CGSN and AT+GSN: %s)",
                 r == NG_AT_TIMEOUT ? "no answer" : text);
    }
    return 0;
}
