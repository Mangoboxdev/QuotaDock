#include "deepseek_budget.h"
#include <math.h>

#define MAX_MONEY_CENTS INT64_C(1000000000000)

const wchar_t *deepseek_currency_symbol(DeepSeekCurrency currency) {
    return currency == DEEPSEEK_USD ? L"$" : L"\u00A5";
}

bool deepseek_money_to_cents(double amount, int64_t *out) {
    if (!out || !isfinite(amount) || fabs(amount) > (double)MAX_MONEY_CENTS / 100.0) return false;
    *out = llround(amount * 100.0);
    return true;
}

static bool budget_period_bounds(int index, time_t now, time_t *start, time_t *end) {
    struct tm date;
    if (localtime_s(&date, &now) != 0) return false;

    int days = index == 0 ? 1 : 7;
    if (days == 7) date.tm_mday -= (date.tm_wday + 6) % 7;
    date.tm_hour = date.tm_min = date.tm_sec = 0;
    date.tm_isdst = -1;
    struct tm next = date;
    next.tm_mday += days;
    *start = mktime(&date);
    *end = mktime(&next);
    return *start > 0 && *start <= now && now < *end;
}

static bool valid_amount(const DeepSeekWalletAmount *amount) {
    return amount->available && amount->balance_cents >= -MAX_MONEY_CENTS &&
           amount->balance_cents <= MAX_MONEY_CENTS && amount->cost_cents >= -1 &&
           amount->cost_cents <= MAX_MONEY_CENTS;
}

static bool valid_entry(const DeepSeekBudgetEntry *entry, int64_t credential_id) {
    if (credential_id <= 0 || entry->credential_id != credential_id ||
        entry->observed_at <= 0 || entry->balance_cents < -MAX_MONEY_CENTS ||
        entry->balance_cents > MAX_MONEY_CENTS || entry->peak_cents < 0 ||
        entry->peak_cents > MAX_MONEY_CENTS || entry->balance_cents > entry->peak_cents ||
        entry->cost_cents < -1 || entry->cost_cents > MAX_MONEY_CENTS) return false;
    for (int i = 0; i < DEEPSEEK_BUDGET_PERIOD_COUNT; i++) {
        const DeepSeekBudgetPeriod *period = &entry->periods[i];
        if (period->started_at <= 0 || period->started_at > entry->observed_at ||
            period->spent_cents < 0 || period->spent_cents > MAX_MONEY_CENTS ||
            (period->partial != 0 && period->partial != 1) ||
            (period->estimated != 0 && period->estimated != 1)) return false;
    }
    return true;
}

bool deepseek_budget_record(DeepSeekBudgetLedger *ledger, const DeepSeekWalletSample *sample, time_t at) {
    if (sample->credential_id <= 0 || (unsigned)sample->source >= DEEPSEEK_SOURCE_COUNT) return false;

    time_t starts[DEEPSEEK_BUDGET_PERIOD_COUNT];
    for (int i = 0; i < DEEPSEEK_BUDGET_PERIOD_COUNT; i++) {
        time_t end;
        if (!budget_period_bounds(i, at, &starts[i], &end)) return false;
    }

    bool changed = false;
    for (int i = 0; i < DEEPSEEK_CURRENCY_COUNT; i++) {
        const DeepSeekWalletAmount *amount = &sample->amounts[i];
        if (!valid_amount(amount)) continue;
        DeepSeekBudgetEntry *entry = &ledger->entries[sample->source][i];
        bool have_previous = valid_entry(entry, sample->credential_id);
        if (have_previous && (entry->observed_at > at ||
            (entry->observed_at == at && entry->balance_cents == amount->balance_cents &&
             entry->cost_cents == amount->cost_cents))) continue;

        int64_t spent = 0;
        bool counter_reset = false;
        bool estimated = amount->cost_cents < 0 || (have_previous && entry->cost_cents < 0);
        if (have_previous) {
            if (amount->cost_cents >= 0 && entry->cost_cents >= 0) {
                counter_reset = amount->cost_cents < entry->cost_cents;
                if (!counter_reset) spent = amount->cost_cents - entry->cost_cents;
            } else if (amount->balance_cents < entry->balance_cents) {
                spent = entry->balance_cents - amount->balance_cents;
            }
        } else {
            *entry = (DeepSeekBudgetEntry){0};
        }

        for (int period_index = 0; period_index < DEEPSEEK_BUDGET_PERIOD_COUNT; period_index++) {
            DeepSeekBudgetPeriod *period = &entry->periods[period_index];
            if (have_previous && period->started_at == starts[period_index]) {
                int64_t total = period->spent_cents + spent;
                period->spent_cents = total < MAX_MONEY_CENTS ? total : MAX_MONEY_CENTS;
                if (counter_reset) period->partial = 1;
                if (estimated) period->estimated = 1;
            } else {
                /* A drop spanning midnight cannot be assigned to either side of the boundary. */
                bool partial = have_previous ? spent > 0 || counter_reset : at != starts[period_index];
                *period = (DeepSeekBudgetPeriod){starts[period_index], 0, partial, estimated};
            }
        }

        entry->credential_id = sample->credential_id;
        entry->observed_at = at;
        entry->balance_cents = amount->balance_cents;
        entry->cost_cents = amount->cost_cents;
        if (entry->peak_cents < amount->balance_cents) entry->peak_cents = amount->balance_cents;
        changed = true;
    }
    return changed;
}

static double wallet_percentage(double cents, int64_t peak_cents) {
    if (peak_cents <= 0) return 0.0;
    return fmin(100.0, 100.0 * fmax(0.0, cents) / (double)peak_cents);
}

DeepSeekBudgetView deepseek_budget_view(const DeepSeekBudgetLedger *ledger,
                                       const DeepSeekWalletSample *sample,
                                       const DeepSeekBudgetSettings *settings, time_t now) {
    DeepSeekBudgetView view = {.mode = settings->mode, .marker_pct = -1.0};
    DeepSeekCurrency currency = sample->displayed_currency;
    if ((unsigned)sample->source >= DEEPSEEK_SOURCE_COUNT ||
        (unsigned)currency >= DEEPSEEK_CURRENCY_COUNT || !valid_amount(&sample->amounts[currency])) return view;

    const DeepSeekBudgetEntry *entry = &ledger->entries[sample->source][currency];
    if (!valid_entry(entry, sample->credential_id)) return view;
    const DeepSeekWalletAmount *amount = &sample->amounts[currency];
    if (entry->balance_cents != amount->balance_cents || entry->cost_cents != amount->cost_cents) return view;

    view.has_balance = true;
    view.peak_cents = entry->peak_cents;
    view.balance_pct = wallet_percentage((double)amount->balance_cents, entry->peak_cents);
    if (settings->mode != DEEPSEEK_BUDGET_DAILY && settings->mode != DEEPSEEK_BUDGET_WEEKLY) return view;

    int index = settings->mode == DEEPSEEK_BUDGET_DAILY ? 0 : 1;
    int limit = settings->limits[currency][index];
    time_t start, end;
    if (limit < 0 || limit > DEEPSEEK_BUDGET_LIMIT_MAX ||
        !budget_period_bounds(index, now, &start, &end)) return view;

    const DeepSeekBudgetPeriod *period = &entry->periods[index];
    bool current = period->started_at == start && entry->observed_at <= now;
    view.has_budget = true;
    view.partial = !current || period->partial != 0;
    view.estimated = current ? period->estimated != 0 : amount->cost_cents < 0;
    view.spent_cents = current ? period->spent_cents : 0;
    view.remaining_cents = limit - view.spent_cents;
    double planned = limit * difftime(now, start) / difftime(end, start);
    /* Reconstruct the opening balance with observed spend and any later top-ups. */
    double target = fmax(0.0, (double)amount->balance_cents + (double)view.spent_cents - planned);
    view.target_cents = llround(target);
    view.marker_pct = wallet_percentage(target, entry->peak_cents);
    view.over_budget = view.remaining_cents < 0;
    view.ahead_of_pace = view.spent_cents > llround(planned);
    return view;
}
