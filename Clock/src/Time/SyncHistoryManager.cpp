#include "SyncHistoryManager.h"
#include <Preferences.h>
#include <string.h>

static Preferences syncPreferences;
static SyncHistoryEntry entries[SYNC_HISTORY_LIMIT];
static uint8_t entryCount = 0;
static bool initialized = false;

void initSyncHistoryManager() {
    if (initialized) return;
    syncPreferences.begin("clocksync", false);
    uint8_t storedCount = syncPreferences.getUChar("count", 0);
    if (storedCount > SYNC_HISTORY_LIMIT) storedCount = SYNC_HISTORY_LIMIT;
    size_t bytes = syncPreferences.getBytesLength("history");
    if (storedCount > 0 && bytes == sizeof(SyncHistoryEntry) * storedCount) {
        syncPreferences.getBytes("history", entries, bytes);
        entryCount = storedCount;
    } else {
        entryCount = 0;
        memset(entries, 0, sizeof(entries));
    }
    initialized = true;
}

void addSyncHistoryEntry(uint32_t timestampUtc, SyncSource source, int32_t differenceSeconds, SyncResult result, const char* details) {
    initSyncHistoryManager();
    if (entryCount >= SYNC_HISTORY_LIMIT) {
        for (uint8_t i = SYNC_HISTORY_LIMIT - 1; i > 0; --i) entries[i] = entries[i - 1];
    } else {
        for (uint8_t i = entryCount; i > 0; --i) entries[i] = entries[i - 1];
        ++entryCount;
    }
    SyncHistoryEntry& e = entries[0];
    memset(&e, 0, sizeof(e));
    e.timestampUtc = timestampUtc;
    e.source = static_cast<uint8_t>(source);
    e.differenceSeconds = differenceSeconds;
    e.result = static_cast<uint8_t>(result);
    if (details) strncpy(e.details, details, sizeof(e.details) - 1);
    syncPreferences.putBytes("history", entries, sizeof(SyncHistoryEntry) * entryCount);
    syncPreferences.putUChar("count", entryCount);
}

uint8_t getSyncHistoryCount() {
    initSyncHistoryManager();
    return entryCount;
}

bool getSyncHistoryEntry(uint8_t index, SyncHistoryEntry& entry) {
    initSyncHistoryManager();
    if (index >= entryCount) return false;
    entry = entries[index];
    return true;
}
