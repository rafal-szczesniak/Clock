#ifndef SYNC_HISTORY_MANAGER_H
#define SYNC_HISTORY_MANAGER_H

#include <Arduino.h>
#include <stdint.h>

static const uint8_t SYNC_HISTORY_LIMIT = 10;

enum SyncSource : uint8_t { SYNC_SOURCE_USER = 0, SYNC_SOURCE_NTP = 1 };
enum SyncResult : uint8_t { SYNC_RESULT_SUCCESS = 0, SYNC_RESULT_FAILED = 1, SYNC_RESULT_NO_ADJUSTMENT = 2 };

struct SyncHistoryEntry {
    uint32_t timestampUtc;
    int32_t differenceSeconds;
    uint8_t source;
    uint8_t result;
    char details[48];
};

void initSyncHistoryManager();
void addSyncHistoryEntry(uint32_t timestampUtc, SyncSource source, int32_t differenceSeconds, SyncResult result, const char* details);
uint8_t getSyncHistoryCount();
bool getSyncHistoryEntry(uint8_t index, SyncHistoryEntry& entry);

#endif
