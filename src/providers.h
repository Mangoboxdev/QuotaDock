#ifndef PROVIDERS_H
#define PROVIDERS_H

#include "quota.h"

void providers_init_defaults(QuotaSnapshot *snap);
uint64_t providers_saved_account(ProviderId id);
bool providers_prune_expired(ProviderQuota *quota, double now);
void providers_fetch_one(ProviderQuota *quota, bool force, volatile LONG *cancel_flag);
void providers_fetch_codex(ProviderQuota *out, bool force);
void providers_fetch_antigravity(ProviderQuota *out, bool force);
void providers_fetch_claude(ProviderQuota *out, bool force);
void providers_fetch_copilot(ProviderQuota *out, bool force);
void providers_fetch_deepseek(ProviderQuota *out, bool force);
void providers_fetch_grok(ProviderQuota *out, bool force, volatile LONG *cancel_flag);
void providers_fetch_cursor(ProviderQuota *out, bool force);
void providers_fetch_opencode(ProviderQuota *out, bool force);
void providers_fetch_kimi(ProviderQuota *out, bool force);
void providers_fetch_minimax(ProviderQuota *out, bool force);
void providers_fetch_all(QuotaSnapshot *snap, bool force);
/* Optional callback runs on provider threads as each selected result arrives. */
typedef void (*ProviderReadyFn)(ProviderId id, const ProviderQuota *quota);
void providers_fetch_cancellable(QuotaSnapshot *snap, const bool selected[PROV_COUNT], bool force,
                                 volatile LONG *cancel_flag, ProviderReadyFn on_ready);

#endif /* PROVIDERS_H */
