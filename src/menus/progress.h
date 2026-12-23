#ifndef NUWORLD_MENUS_PROGRESS_H
#define NUWORLD_MENUS_PROGRESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* best last: flag in the save, ObjTab */
#define NW_GRADES(X) \
    X(SAPPHIRE, 0x0001, 3) \
    X(GOLD, 0x0002, 2) \
    X(PLATINUM, 0x0004, 1)

#define NW_GRADE_ID(id, ...) NW_GRADE_##id,
typedef enum NwGrade { NW_GRADES(NW_GRADE_ID) NW_GRADE_COUNT } NwGrade;
#undef NW_GRADE_ID

#define NW_GRADES_MOST 6
#define NW_LEVELS 35
#define NW_ROOMS 6
#define NW_ROOM_CARDS 6
#define NW_ROOM_NEEDS 5
#define NW_CARD_LOCKS 2
#define NW_CARD_ROWS 4

typedef struct NwGradeInfo {
    uint16_t flag;
    uint8_t object;
} NwGradeInfo;

extern const NwGradeInfo nw_grades[NW_GRADE_COUNT];

typedef enum NwLevelGem {
    NW_LEVEL_GEM_NONE,
    NW_LEVEL_GEM_CLEAR,
    NW_LEVEL_GEM_RED,
    NW_LEVEL_GEM_GREEN,
    NW_LEVEL_GEM_BLUE,
    NW_LEVEL_GEM_YELLOW,
    NW_LEVEL_GEM_PURPLE,
    NW_LEVEL_GEM_COUNT,
} NwLevelGem;

typedef struct NwLevelFacts {
    int8_t room; /* -1: not in the Warp Room */
    bool boss;
} NwLevelFacts;

typedef struct NwLevelTimes {
    int best; /* 1/300 s, 0: none */
    int grade[NW_GRADES_MOST];
} NwLevelTimes;

typedef struct NwRoomFacts {
    int8_t level[NW_ROOM_CARDS];
    uint8_t flags;
} NwRoomFacts;

typedef struct NwCount {
    int won, all;
} NwCount;

typedef struct NwLevelItems {
    bool crystal, crate_gem, relic;
    NwLevelGem gem;
} NwLevelItems;

typedef enum NwLockKind { NW_LOCK_BOSS, NW_LOCK_CRYSTALS, NW_LOCK_RELICS } NwLockKind;

typedef struct NwLock {
    NwLockKind kind;
    int boss;
    NwCount count;
} NwLock;

typedef struct NwLevelCard {
    int level; /* -1: no card */
    bool open, boss, beaten;
    NwLevelItems can, won;
    int best;
    NwLevelTimes time;
    int locks;
    NwLock lock[NW_CARD_LOCKS];
} NwLevelCard;

typedef struct NwRoom {
    bool open;
    NwCount crystals, crate_gems, gems, relics;
    NwLevelCard card[NW_ROOM_CARDS];
} NwRoom;

typedef struct NwPlace {
    int room, card;
} NwPlace;

typedef enum NwStatus {
    NW_STATUS_NONE,
    NW_STATUS_LOCKED,
    NW_STATUS_BEATEN,
    NW_STATUS_NEW,
    NW_STATUS_MISSING,
    NW_STATUS_TIME,
} NwStatus;

typedef enum NwNeed {
    NW_NEED_CRYSTAL,
    NW_NEED_CRATE_GEM,
    NW_NEED_GEM,
    NW_NEED_RELIC,
    NW_NEED_NEXT_RELIC,
} NwNeed;

typedef struct NwNeedRow {
    NwNeed need;
    int grade;
    bool after_crystal;
} NwNeedRow;

typedef struct NwProgress {
    char name[16]; /* the game's encoding */
    NwCount percent, crystals, gems, crate_gems, clear_gems, relics;
    bool gem[NW_LEVEL_GEM_COUNT];
    int grades;
    struct {
        int won;
        uint8_t object;
    } grade[NW_GRADES_MOST];
    NwLevelItems can, won;
    int best;
    NwRoom room[NW_ROOMS];
    NwPlace start;
} NwProgress;

void nw_progress_count(NwProgress *p, const NwGradeInfo *grades, int ngrades, const NwLevelFacts *levels,
                       const uint32_t *flags, int nlevels, int level);
void nw_progress_rooms(NwProgress *p, const NwGradeInfo *grades, const NwRoomFacts *rooms, const uint32_t *flags,
                       const NwLevelTimes *times, int relics);
void nw_progress_start(NwProgress *p, int level, int hub, int last_hub);

NwStatus nw_card_status(const NwLevelCard *c, int *missing);
int nw_card_rows(const NwLevelCard *c, int grades, NwNeedRow row[NW_CARD_ROWS]);
void nw_card_time(char *text, size_t size, int time);

#endif
