#ifndef DEEPSEEK_BUDGET_H
#define DEEPSEEK_BUDGET_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <wchar.h>

typedef enum {
    DEEPSEEK_CNY = 0,
    DEEPSEEK_USD,
    DEEPSEEK_CURRENCY_COUNT
} DeepSeekCurrency;

typedef enum {
    DEEPSEEK_HARNESS = 0,
    DEEPSEEK_API,
    DEEPSEEK_SOURCE_COUNT
} DeepSeekSource;

typedef enum {
    DEEPSEEK_BUDGET_OFF = 0,
    DEEPSEEK_BUDGET_DAILY,
    DEEPSEEK_BUDGET_WEEKLY
} DeepSeekBudgetMode;

enum {
    DEEPSEEK_BUDGET_PERIOD_COUNT = 2,
    DEEPSEEK_BUDGET_LIMIT_MAX = 100000000,
    DEEPSEEK_BUDGET_UNSET = -1
};

typedef struct {
    DeepSeekBudgetMode mode;
    int limits[DEEPSEEK_CURRENCY_COUNT][DEEPSEEK_BUDGET_PERIOD_COUNT];
} DeepSeekBudgetSettings;

typedef struct {
    int64_t balance_cents;
    int64_t cost_cents;       /* Provider cumulative cost when available, otherwise -1 */
    bool available;
} DeepSeekWalletAmount;

typedef struct {
    int64_t credential_id;
    DeepSeekSource source;
    DeepSeekCurrency displayed_currency;
    DeepSeekWalletAmount amounts[DEEPSEEK_CURRENCY_COUNT];
} DeepSeekWalletSample;

typedef struct {
    int64_t started_at;
    int64_t spent_cents;
    int64_t partial;
    int64_t estimated;
} DeepSeekBudgetPeriod;

/* On-disk LedgerV1 uses fixed-width fields so the portable INI works across builds. */
typedef struct {
    int64_t credential_id;
    int64_t observed_at;
    int64_t balance_cents;
    int64_t cost_cents;
    int64_t peak_cents;
    DeepSeekBudgetPeriod periods[DEEPSEEK_BUDGET_PERIOD_COUNT];
} DeepSeekBudgetEntry;

typedef struct {
    DeepSeekBudgetEntry entries[DEEPSEEK_SOURCE_COUNT][DEEPSEEK_CURRENCY_COUNT];
} DeepSeekBudgetLedger;

typedef struct {
    DeepSeekBudgetMode mode;
    bool has_balance;
    bool has_budget;
    bool partial;
    bool estimated;
    bool over_budget;
    bool ahead_of_pace;
    int64_t peak_cents;
    int64_t spent_cents;
    int64_t remaining_cents;
    int64_t target_cents;
    double balance_pct;
    double marker_pct;
} DeepSeekBudgetView;

const wchar_t *deepseek_currency_symbol(DeepSeekCurrency currency);
bool deepseek_money_to_cents(double amount, int64_t *out);
bool deepseek_budget_record(DeepSeekBudgetLedger *ledger, const DeepSeekWalletSample *sample, time_t at);
DeepSeekBudgetView deepseek_budget_view(const DeepSeekBudgetLedger *ledger,
                                       const DeepSeekWalletSample *sample,
                                       const DeepSeekBudgetSettings *settings, time_t now);

#endif /* DEEPSEEK_BUDGET_H */
