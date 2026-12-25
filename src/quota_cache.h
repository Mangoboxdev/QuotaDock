#ifndef QUOTA_CACHE_H
#define QUOTA_CACHE_H

#include "quota.h"

/* Only Codex and Antigravity have a stable identity available before network I/O. */
bool quota_cache_load(ProviderQuota *q, double now);
bool quota_cache_save(const ProviderQuota *q, double now);
bool quota_cache_due(const ProviderQuota *before, const ProviderQuota *after, time_t saved_at);

#endif
