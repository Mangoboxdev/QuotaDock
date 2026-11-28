#ifndef PROVIDERS_H
#define PROVIDERS_H

#include "quota.h"

void providers_init_defaults(QuotaSnapshot *snap);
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
void providers_fetch_all_cancellable(QuotaSnapshot *snap, bool force, volatile LONG *cancel_flag);

#endif /* PROVIDERS_H */
