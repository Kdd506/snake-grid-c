#ifndef EXTRAS_H
#define EXTRAS_H
#include <stddef.h> // 引入 size_t
#include "game.h" // 复用 Game、Mode 和 Result 的定义。 main.c 包含 extras.h 后也能使用这些类型。

typedef struct Snapshot Snapshot; // 声明
// 压栈和出栈都会改变最新快照的地址，所以 history 用二级指针。
int history_push(Snapshot **history, const Game *game);
int history_pop(Snapshot **history, Game *game);
void history_free(Snapshot *history); // 从当前最新节点一路释放旧快照，只要沿链向前走即可，所以传一级指针

enum { RANK_LIMIT = 5 }; // 榜单容量固定为 5
typedef struct { int score, eaten; unsigned long long steps; } Score; // 记录分数、吃食数和步数
typedef struct { Score entries[RANK_LIMIT]; int count; } Ranking; // count 记录其中真正用了几个位置
void ranking_add(Ranking *ranking, Score score);
// 向榜单插入一条成绩。ranking 传地址，score 直接传一份成绩的值
int ranking_load(Ranking *ranking, const char *path); // 从指定文件读成绩
int ranking_save(const Ranking *ranking, const char *path);
// const 表示保存函数只读取这份榜单，不改名次
typedef struct { unsigned long long step; int direction; } Turn;
typedef struct {
    Turn *turns;
    size_t count, capacity; // 已记下的转向次数和当前能容纳的总条数。
    Mode mode;
    unsigned seed; // 用相同的种子重现随机食物的位置。
    Score final;
    int length;
    Result result;
} Replay; // 组成一种叫 Replay 的类型。Game 描述现在，Replay 提供重走一局所需的信息
int replay_add(Replay *replay, unsigned long long step, int direction);
void replay_free(Replay *replay); // 归还为转向清单申请的内存，随后重置这份回放
int replay_save(const Replay *replay, const char *path);
const char *replay_load(Replay *replay, const char *path);
// 返回 1 表示走了一步，0 表示终局核对通过，-1 表示记录与实际不符。
int replay_step(const Replay *replay, Game *game, size_t *turn);
#endif
