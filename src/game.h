#ifndef GAME_H // 看是否预先定义
#define GAME_H

#define MAP_PATH "maps/training.snake"
enum { MAX_WIDTH = 40, MAX_HEIGHT = 25, MAX_GOAL = 50 }; // 枚举地图的最大长宽和目标吃食数的上限
typedef enum { UP, RIGHT, DOWN, LEFT } Direction;
typedef enum { BASE, CHALLENGE, RANDOM, UNDO, MODE_COUNT } Mode;
// 菜单用 1 到 4，减 1 后得到基础 0、挑战 1、随机 2、撤销 3。MODE_COUNT 表示模式总数。
typedef enum { RUNNING, WALL, EDGE, BODY, OBSTACLE, GOAL, FULL, QUIT } Result;
// Result 记录当前状态。0 表示还在跑，后面依次是撞墙、越界、撞自己、撞障碍、达标、满图、退出。这样只用一个变量就能说明为何结束。
typedef enum { NORMAL, BONUS } FoodKind; // NORMAL=0 是普通食物，BONUS=1 是奖励食物
typedef struct { int cell, life; FoodKind kind; } Food; // Food 里的 cell 是格号，life 是剩余步数（或说是寿命），kind 是种类
typedef struct {
    int width, height, goal, start_ms, interval_ms, length;
    char *terrain;                // 每格存一个地形符号，terrain 保存这段内存的起始地址。
    int *body;                    // body[0] 是蛇头，格号 = y * width + x。
    Direction direction;          // 当前朝向，决定下一步在哪个方向找邻格。
    Food food;                    // cell 等于 -1 表示当前没有食物。
    int eaten, score;             // 吃食数用于判断是否过关，分数用于排名。
    unsigned long long steps;     // 统计尝试移动的次数，撞墙的那一步也算。
    Result result;
    Mode mode;
} Game; // 这个类型就表示游戏当前的状态，包括地图信息，从蛇头到蛇尾的格子编号、当前蛇长、朝向。食物所在格子、种类、特殊食物剩余步数。吃食与得分，当前模式、游戏结果、获胜需要吃几个食物等等

const char *game_load(Game *game, const char *path, Mode mode, unsigned seed); // 右边依次传局面地址、路径、模式、随机种子。
void game_free(Game *game); // 释放那一局申请的数组并把局面清零。
int key_direction(int key); // 输入一个按键编码，输出方向编号。
int can_turn(Direction current, int request); // current 是当前方向，request 是想转去的方向。
int next_cell(const Game *game, int cell, Direction direction);
int occupied(const Game *game, int cell, int length); // 询问某格是否被前 length 节占用。
void game_step(Game *game, int request); // 推进一格
#endif
