#ifndef WEREAD_RESOURCE_DIAGNOSTICS_H
#define WEREAD_RESOURCE_DIAGNOSTICS_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

/* Diagnostic-only counters for resource policy decisions and final SoupMessage
 * status classes. Never retain an address, response, or certificate value. */
enum {
    RESOURCE_DIAG_MAX_COUNT = 9999,
    RESOURCE_DIAG_MAX_REPORTS = 16
};
#define RESOURCE_DIAG_INTERVAL_US INT64_C(5000000)

typedef enum {
    RESOURCE_BLOCK_HTTP,
    RESOURCE_BLOCK_OTHER,
    RESOURCE_BLOCK_REDIRECT,
    RESOURCE_CANCELLED,
    RESOURCE_TLS_FAILURE,
    RESOURCE_TRANSPORT_FAILURE,
    RESOURCE_CLIENT_ERROR,
    RESOURCE_SERVER_ERROR,
    RESOURCE_COUNT_SIZE
} ResourceDiagnosticCounter;

typedef struct {
    bool enabled;
    unsigned cycle;
    unsigned reports;
    unsigned counts[RESOURCE_COUNT_SIZE];
    int64_t report_after;
} ResourceDiagnostics;

static inline void resource_diagnostics_begin(ResourceDiagnostics *diag, bool enabled,
                                              int64_t now)
{
    diag->enabled = enabled && diag->reports < RESOURCE_DIAG_MAX_REPORTS;
    memset(diag->counts, 0, sizeof(diag->counts));
    if (diag->enabled) {
        if (diag->cycle < RESOURCE_DIAG_MAX_COUNT) ++diag->cycle;
        diag->report_after = now + RESOURCE_DIAG_INTERVAL_US;
    }
}

static inline void resource_diagnostics_count(ResourceDiagnostics *diag,
                                              ResourceDiagnosticCounter category)
{
    if (diag->enabled && diag->counts[category] < RESOURCE_DIAG_MAX_COUNT)
        ++diag->counts[category];
}

/* Called only for a request that the existing security policy is blocking.
 * Redirects have their own bucket regardless of the blocked target scheme. */
static inline void resource_diagnostics_block(ResourceDiagnostics *diag,
                                              const char *uri, bool redirect)
{
    if (!diag->enabled) return;
    ResourceDiagnosticCounter category = redirect ? RESOURCE_BLOCK_REDIRECT :
        (uri && !strncasecmp(uri, "http:", 5) ? RESOURCE_BLOCK_HTTP : RESOURCE_BLOCK_OTHER);
    resource_diagnostics_count(diag, category);
}

/* libsoup 2.4 assigns 1 to cancellation, 6 to SSL errors and 11 to TLS
 * errors. Other pre-HTTP statuses are grouped as transport failures. */
static inline void resource_diagnostics_status(ResourceDiagnostics *diag, unsigned status)
{
    if (!diag->enabled) return;
    if (status == 1) resource_diagnostics_count(diag, RESOURCE_CANCELLED);
    else if (status == 6 || status == 11)
        resource_diagnostics_count(diag, RESOURCE_TLS_FAILURE);
    else if (status < 100) resource_diagnostics_count(diag, RESOURCE_TRANSPORT_FAILURE);
    else if (status >= 400 && status < 500)
        resource_diagnostics_count(diag, RESOURCE_CLIENT_ERROR);
    else if (status >= 500 && status < 600)
        resource_diagnostics_count(diag, RESOURCE_SERVER_ERROR);
}

/* Summaries contain only fixed labels and bounded counters. Forced summaries
 * at document completion/navigation/exit still respect the per-session cap.
 * Successful requests never create a log entry or increment a counter. */
static inline bool resource_diagnostics_summary(ResourceDiagnostics *diag,
                                                int64_t now, bool force,
                                                char *message, size_t capacity)
{
    if (!diag->enabled || (!force && now < diag->report_after)) return false;
    bool changed = false;
    for (size_t i = 0; i < RESOURCE_COUNT_SIZE; ++i)
        changed = changed || diag->counts[i] != 0;
    if (!changed) {
        if (!force) diag->report_after = now + RESOURCE_DIAG_INTERVAL_US;
        return false;
    }

    int length = snprintf(message, capacity,
        "resources cycle=%u block_http=%u block_other=%u block_redirect=%u "
        "cancel=%u tls=%u transport=%u http4xx=%u http5xx=%u",
        diag->cycle, diag->counts[RESOURCE_BLOCK_HTTP],
        diag->counts[RESOURCE_BLOCK_OTHER], diag->counts[RESOURCE_BLOCK_REDIRECT],
        diag->counts[RESOURCE_CANCELLED], diag->counts[RESOURCE_TLS_FAILURE],
        diag->counts[RESOURCE_TRANSPORT_FAILURE], diag->counts[RESOURCE_CLIENT_ERROR],
        diag->counts[RESOURCE_SERVER_ERROR]);
    if (length < 0 || (size_t)length >= capacity) return false;

    memset(diag->counts, 0, sizeof(diag->counts));
    diag->report_after = now + RESOURCE_DIAG_INTERVAL_US;
    if (++diag->reports >= RESOURCE_DIAG_MAX_REPORTS) diag->enabled = false;
    return true;
}

#endif
