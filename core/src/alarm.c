#include "kt/alarm.h"

kt_alarm_level_t kt_alarm_level(int64_t overdue_ms)
{
    if (overdue_ms < 0) return KT_ALARM_SILENT;
    if (overdue_ms < KT_ALARM_GENTLE_UNTIL_MS) return KT_ALARM_GENTLE;
    if (overdue_ms < KT_ALARM_NOTICE_UNTIL_MS) return KT_ALARM_NOTICE;
    if (overdue_ms < KT_ALARM_URGENT_UNTIL_MS) return KT_ALARM_URGENT;
    if (overdue_ms < KT_ALARM_MAX_UNTIL_MS) return KT_ALARM_MAX;
    if (overdue_ms < KT_ALARM_REMINDER_UNTIL_MS) return KT_ALARM_REMINDER;
    return KT_ALARM_SILENT;
}
