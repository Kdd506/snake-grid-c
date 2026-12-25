#include "extras.h"
#include "platform.h"
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 每走一步前存一份局面。最新的快照在栈顶，previous 指向上一步。
struct Snapshot {
    Snapshot *previous;
    Game state;
    // 数组放在节点末尾，申请空间时按这一步的蛇长确定大小。
    int body[];
};

int history_push(Snapshot **history, const Game *g)
{
    size_t bytes = (size_t)g->length * sizeof *g->body;
    // 一次申请节点和蛇身数组，之后只需要释放一次。
    Snapshot *node = malloc(sizeof *node + bytes);
    if (!node) return 0;
    node->previous = *history;
    node->state = *g;            // 地形在开局后不再改变，各次快照可以共用它。
    // 只复制 Game 会共用同一块蛇身内存，还要单独复制每节的格号。
    node->state.body = NULL;
    memcpy(node->body, g->body, bytes);
    *history = node;
    return 1;
}

int history_pop(Snapshot **history, Game *g)
{
    Snapshot *node = *history;
    if (!node) return 0;
    // 先保存当前数组的地址，再还原分数、步数、食物等字段。
    int *body = g->body;
    *g = node->state;
    g->body = body;
    // 按恢复后的旧长度拷回蛇身，撤销吃食时蛇长也会变短。
    memcpy(body, node->body, (size_t)g->length * sizeof *body);
    *history = node->previous;
    free(node);
    return 1;
}

void history_free(Snapshot *history)
{
    while (history) {
        // 释放节点前先记下前一个节点的位置。
        Snapshot *previous = history->previous;
        free(history);
        history = previous;
    }
}

// 返回 1 表示读到一行，0 表示文件读完，-1 表示记录有误。
enum { LINE_SIZE = 160, TEMP_PATH_SIZE = 260 };
static int read_line(FILE *file, char line[LINE_SIZE])
{
    int ch, len = 0, invalid = 0;
    while ((ch = fgetc(file)) != EOF && ch != '\n') {
        // 留一字节给字符串结束符。遇到坏数据仍读完本行，避免下一行错位。
        if (len < LINE_SIZE - 1 && ch != 0) line[len++] = (char)ch;
        else invalid = 1;
    }
    if (len && line[len - 1] == '\r') --len;
    line[len] = '\0';
    if (invalid || ferror(file)) return -1;
    return ch != EOF || len != 0;
}

// 把一行拆成指定个数的非负整数，拒绝多余字段和超出范围的数字。
static int fields(const char *line, unsigned long long *values, int count)
{
    for (int i = 0; i < count; ++i) {
        while (*line == ' ' || *line == '\t') ++line;
        if (!isdigit((unsigned char)*line)) return 0;
        char *end;
        errno = 0;
        // end 会指向数字后面的第一个字符，供下一次转换接着读。
        values[i] = strtoull(line, &end, 10);
        if (errno == ERANGE || (*end && *end != ' ' && *end != '\t')) return 0;
        line = end;
    }
    while (*line == ' ' || *line == '\t') ++line;
    return *line == '\0';
}

// 先写临时文件，写完并成功关闭后才替换正式存档。
static FILE *open_temp(const char *path, char temp[TEMP_PATH_SIZE])
{
    int len = snprintf(temp, TEMP_PATH_SIZE, "%s.tmp", path);
    return len >= 0 && len < TEMP_PATH_SIZE ? fopen(temp, "w") : NULL;
}

static int finish_save(FILE *file, const char *temp, const char *path)
{
    int ok = !ferror(file);
    if (fclose(file) != 0) ok = 0;
    if (ok && replace_file(temp, path)) return 1;
    remove(temp);
    return 0;
}

void ranking_add(Ranking *r, Score score)
{
    int index = 0;
    // 分数更高或相同的旧成绩都排在前面，同分时先入榜者优先。
    while (index < r->count && r->entries[index].score >= score.score) ++index;
    if (index == RANK_LIMIT) return;
    if (r->count < RANK_LIMIT) ++r->count;
    // 从后往前挪出一个位置，避免覆盖下一条还没移动的成绩。
    for (int i = r->count - 1; i > index; --i) r->entries[i] = r->entries[i - 1];
    r->entries[index] = score;
}

static int score_valid(unsigned long long score, unsigned long long eaten,
                       unsigned long long steps)
{
    // 每步最多吃一份食物，每份计 10 分或 20 分。
    return eaten <= MAX_GOAL && eaten <= steps && score % 10 == 0 &&
           score >= eaten * 10 && score <= eaten * 20;
}

int ranking_load(Ranking *r, const char *path)
{
    *r = (Ranking){0};
    FILE *file = fopen(path, "rb");
    // 第一次运行可能还没有榜单，此时按空榜处理。
    if (!file) return errno == ENOENT;
    char line[LINE_SIZE];
    unsigned long long v[3];
    int ok = 1, status;
    while ((status = read_line(file, line)) != 0) {
        // 合法成绩照常入榜。坏行只记录读取失败，不丢掉其他成绩。
        if (status > 0 && fields(line, v, 3) && score_valid(v[0], v[1], v[2]))
            ranking_add(r, (Score){(int)v[0], (int)v[1], v[2]});
        else ok = 0;
        if (ferror(file)) break;
    }
    fclose(file);
    return ok;
}

int ranking_save(const Ranking *r, const char *path)
{
    char temp[TEMP_PATH_SIZE];
    FILE *file = open_temp(path, temp);
    if (!file) return 0;
    for (int i = 0; i < r->count; ++i) {
        Score e = r->entries[i];
        fprintf(file, "%d %d %llu\n", e.score, e.eaten, e.steps);
    }
    return finish_save(file, temp, path);
}

int replay_add(Replay *r, unsigned long long step, int direction)
{
    if (r->count == r->capacity) {
        // 在容量翻倍和计算总字节数之前，先排除整数溢出。
        if (r->capacity > SIZE_MAX / sizeof *r->turns / 2) return 0;
        size_t capacity = r->capacity ? 2 * r->capacity : 16;
        // 先用临时指针接收新地址，扩容失败时原来的记录依然可以释放。
        Turn *turns = realloc(r->turns, capacity * sizeof *turns);
        if (!turns) return 0;
        r->turns = turns;
        r->capacity = capacity;
    }
    // 只记录转向发生的步号和新方向，直行由回放程序补出。
    r->turns[r->count++] = (Turn){step, direction};
    return 1;
}

void replay_free(Replay *r)
{
    free(r->turns);
    *r = (Replay){0};
}

int replay_save(const Replay *r, const char *path)
{
    char temp[TEMP_PATH_SIZE];
    FILE *file = open_temp(path, temp);
    if (!file) return 0;
    // 先写版本、模式与种子、终局统计，再逐行写转向。
    fprintf(file, "SNAKE_REPLAY 1\n%d %u\n%llu %d %d %d %d\n", (int)r->mode, r->seed,
            r->final.steps, r->final.score, r->final.eaten, r->length, (int)r->result);
    for (size_t i = 0; i < r->count; ++i)
        fprintf(file, "%llu %d\n", r->turns[i].step, r->turns[i].direction);
    return finish_save(file, temp, path);
}

static const char *read_replay(Replay *r, FILE *file)
{
    char line[LINE_SIZE];
    unsigned long long v[5];
    if (read_line(file, line) != 1 || strcmp(line, "SNAKE_REPLAY 1"))
        return "缺少回放文件头或回放版本错误";
    if (read_line(file, line) != 1 || !fields(line, v, 2) || v[0] >= MODE_COUNT || v[1] > UINT_MAX)
        return "模式编号或随机种子无效";
    r->mode = (Mode)v[0];
    r->seed = (unsigned)v[1];
    // 结算行按步数、分数、吃食数、蛇长和结果编号排列。
    if (read_line(file, line) != 1 || !fields(line, v, 5) ||
        !score_valid(v[1], v[2], v[0]) || v[3] < 3 + v[2] || v[3] > MAX_WIDTH * MAX_HEIGHT ||
        v[4] <= RUNNING || v[4] > QUIT || (v[0] == 0 && v[4] != QUIT))
        return "回放结算数据无效";
    r->final = (Score){(int)v[1], (int)v[2], v[0]};
    r->length = (int)v[3];
    r->result = (Result)v[4];
    unsigned long long previous = 0;
    int status;
    while ((status = read_line(file, line)) != 0) {
        // 转向的步号必须严格递增，且不能超过总步数。
        if (status < 0 || !fields(line, v, 2) || v[0] <= previous ||
            v[0] > r->final.steps || v[1] > LEFT) return "回放的步数或方向无效";
        if (!replay_add(r, v[0], (int)v[1])) return "内存不足";
        previous = v[0];
    }
    return NULL;
}

const char *replay_load(Replay *r, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return "无法打开文件";
    const char *error = read_replay(r, file);
    fclose(file);
    if (error) replay_free(r);
    return error;
}

int replay_step(const Replay *r, Game *g, size_t *turn)
{
    if (g->steps < r->final.steps) {
        if (g->result != RUNNING) return -1;
        int request = -1;
        // *turn 是下一条记录的下标。步号没到时沿用原方向。
        if (*turn < r->count && r->turns[*turn].step == g->steps + 1) {
            request = r->turns[*turn].direction;
            if (!can_turn(g->direction, request)) return -1;
            ++*turn;
        }
        // 与实际游戏共用移动规则，保证两次对同一指令的处理一致。
        game_step(g, request);
        return 1;
    }
    // 按 Q 退出不会多走一步，因此需要在最后单独恢复这个结束原因。
    if (g->result == RUNNING && r->result == QUIT) g->result = QUIT;
    // 检查转向是否用完，再逐项核对终局数据。
    return *turn == r->count && g->steps == r->final.steps && g->score == r->final.score &&
           g->eaten == r->final.eaten && g->length == r->length && g->result == r->result ? 0 : -1;
}
