#ifndef CONFIG_H
#define CONFIG_H

#include "quota.h"

void config_init_defaults(AppConfig *cfg);
void config_get_ini_path(wchar_t *out, size_t cap);
void config_load(AppConfig *cfg);
void config_save(const AppConfig *cfg);
void config_load_deepseek_ledger(DeepSeekBudgetLedger *ledger);
bool config_save_deepseek_ledger(DeepSeekBudgetLedger *ledger);

/* Windows HKCU Run registry autostart */
bool config_is_autostart_enabled(void);
bool config_set_autostart(bool enable);
/* If autostart is enabled and portable exe was moved to a new path, silently update registry */
void config_sync_autostart_path(void);

#endif /* CONFIG_H */
