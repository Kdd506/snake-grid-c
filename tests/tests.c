#include "extras.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "测试失败，第 %d 行：%s\n", __LINE__, #condition); exit(EXIT_FAILURE); \
} } while (0)
#define TEMP_MAP "tests/scratch-map.tmp"
#define TEMP_RANK "tests/scratch-rank.tmp"
#define TEMP_REPLAY "tests/scratch-replay.tmp"

static int fail_after = -1, allocations;

// 模拟地图或蛇身申请失败，检查退出时是否还持有内存。
void *test_malloc(size_t size)
{
    if (fail_after == 0) return NULL;
    if (fail_after > 0) --fail_after;
    void *ptr = malloc(size);
    if (ptr) ++allocations;
    return ptr;
}

void test_free(void *ptr)
{
    if (ptr) --allocations;
    free(ptr);
}

static Game start(Mode mode)
{
    Game g = {0};
    CHECK(game_load(&g, MAP_PATH, mode, 42) == NULL);
    return g;
}

static int xy(const Game *g, int x, int y) { return y * g->width + x; }

static void repeat(Game *g, int direction, int steps)
{
    for (int i = 0; i < steps; ++i) game_step(g, i == 0 ? direction : -1);
}

// 固定输入序列便于比较基础、挑战和回放的最终状态。
static void win_route(Game *g)
{
    repeat(g, -1, 3);
    repeat(g, DOWN, 1);
    repeat(g, LEFT, 5);
    repeat(g, UP, 1);
    repeat(g, RIGHT, 1);
}

static void test_classic(void)
{
    Game g = start(BASE);
    CHECK(g.width == 30 && g.height == 25 && g.length == 3 && g.start_ms == 300 &&
          g.interval_ms == 300 && g.food.cell == xy(&g, 5, 1) && g.goal == 3);
    CHECK(key_direction('a') == LEFT && key_direction('W') == UP && key_direction('!') == -1);
    game_step(&g, -1);
    CHECK(g.body[0] == xy(&g, 4, 1) && g.body[1] == xy(&g, 3, 1) && g.body[2] == xy(&g, 2, 1) &&
          g.length == 3 && g.score == 0 && g.steps == 1 && g.terrain[xy(&g, 1, 1)] == '.');
    puts("通过：基础模式第 1 步，蛇身 [(4,1),(3,1),(2,1)]，蛇长 3，得分 0。");
    game_step(&g, -1);
    CHECK(g.body[0] == xy(&g, 5, 1) && g.body[1] == xy(&g, 4, 1) &&
          g.body[2] == xy(&g, 3, 1) && g.body[3] == xy(&g, 2, 1) &&
          g.length == 4 && g.score == 10 && g.food.cell == xy(&g, 1, 1) && g.eaten == 1 && g.steps == 2);
    puts("通过：基础模式第 2 步，蛇身 [(5,1),(4,1),(3,1),(2,1)]，蛇长 4，得分 10，新食物 (1,1)。");
    repeat(&g, -1, 30);
    CHECK(g.body[0] == xy(&g, 28, 1) && g.length == 4 && g.steps == 26 && g.result == WALL && g.score == 10);
    puts("通过：向右直行，第 26 步撞墙，蛇头 (28,1)，蛇长 4，得分 10。");
    game_free(&g);

    g = start(BASE);
    game_step(&g, LEFT);
    CHECK(g.body[0] == xy(&g, 4, 1) && g.direction == RIGHT && g.steps == 1 && g.result == RUNNING);
    puts("通过：忽略掉头，向右移动到 (4,1)。");
    game_free(&g);

    g = start(BASE);
    game_step(&g, UP);
    CHECK(g.result == WALL && g.steps == 1 && g.direction == UP && g.score == 0 &&
          g.body[0] == xy(&g, 3, 1) && g.body[1] == xy(&g, 2, 1) && g.body[2] == xy(&g, 1, 1));
    puts("通过：向上第 1 步撞墙，保留原蛇身和得分。");
    game_free(&g);

    g = start(BASE);
    win_route(&g);
    CHECK(g.result == GOAL && g.steps == 11 && g.score == 30 && g.eaten == 3 &&
          g.length == 6 && g.body[0] == xy(&g, 2, 1) && g.food.cell == -1);
    puts("通过：基础模式第 11 步获胜，得分 30，蛇长 6，蛇头 (2,1)，食物清空。");
    game_free(&g);
}

static void test_collisions(void)
{
    for (int length = 4; length <= 5; ++length) {
        Game g = start(BASE);
        int body[] = {xy(&g, 2, 2), xy(&g, 2, 3), xy(&g, 3, 3), xy(&g, 3, 2), xy(&g, 4, 2)};
        memcpy(g.body, body, (size_t)length * sizeof *body);
        g.length = length;              /* initial length in this fixture */
        g.direction = UP;
        game_step(&g, RIGHT);
        CHECK(g.steps == 1 && g.score == 0 && g.length == length);
        if (length == 4) CHECK(g.result == RUNNING && g.body[0] == xy(&g, 3, 2) && g.body[3] == xy(&g, 3, 3));
        else CHECK(g.result == BODY && g.body[0] == xy(&g, 2, 2));
        game_free(&g);
    }
    Game g = start(BASE);
    int body[] = {xy(&g, 2, 2), xy(&g, 2, 3), xy(&g, 3, 3), xy(&g, 3, 2)};
    memcpy(g.body, body, sizeof body);
    g.length = 4;
    g.direction = UP;
    g.food.cell = body[3];             /* synthetic fixture: force a growth attempt at the tail */
    game_step(&g, RIGHT);
    CHECK(g.result == BODY && g.length == 4 && g.score == 0);
    game_free(&g);

    g = start(BASE);
    g.body[0] = xy(&g, 29, 1); g.body[1] = xy(&g, 28, 1); g.body[2] = xy(&g, 27, 1);
    g.terrain[g.body[0]] = '.';
    game_step(&g, -1);
    CHECK(g.result == EDGE && g.body[0] == xy(&g, 29, 1) && g.steps == 1);
    game_free(&g);
    puts("通过：普通移动可进旧尾格，增长及非尾碰撞正确结束，开放边界可检测越界。");
}

static void write_text(const char *path, const char *text)
{
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    CHECK(fputs(text, file) >= 0 && fclose(file) == 0);
}

static void test_maps(void)
{
    const char *rows = "W9\nW1E7W1\nW1E7W1\nW1E7W1\nW1E7W1\nW1E7W1\nW9\n";
    const char *header = "SNAKE 1\n9 7 3 300\n3 D\n3 1 2 1 1 1\n5 1\n";
    const struct { const char *prefix, *data, *error; } cases[] = {
        {"", "SNAKE 2\n", "版本首行必须为 SNAKE 1"},
        {"SNAKE 1\n", "9 7 3 300 4\n", "宽度、高度"},
        {"SNAKE 1\n", "9 7 0 300\n", "宽度、高度"},
        {"SNAKE 1\n", "41 7 3 300\n", "宽度、高度"},
        {"SNAKE 1\n", "9 7 3 99\n", "宽度、高度"},
        {"SNAKE 1\n9 7 3 300\n", "3 d\n", "初始蛇长或方向"},
        {"SNAKE 1\n9 7 3 300\n3 D\n", "3 1 1 1 2 1\n", "不连续"},
        {"SNAKE 1\n9 7 3 300\n3 D\n", "3 1 2 1 3 1\n", "重复"},
        {"SNAKE 1\n9 7 3 300\n3 D\n", "3 1 2 1 1 1 0 0\n", "蛇身坐标过多"},
        {"SNAKE 1\n9 7 3 300\n3 W\n", "3 1 2 1 1 1\n", "蛇头和蛇颈"},
        {"SNAKE 1\n9 7 3 300\n3 D\n3 1 2 1 1 1\n", "2 1\n", "食物落在蛇身上"},
        {"SNAKE 1\n9 7 3 300\n3 D\n3 1 2 1 1 1\n5 0\n", rows, "食物落在墙上"},
        {"SNAKE 1\n9 7 3 300\n3 D\n3 0 2 0 1 0\n5 1\n", rows, "蛇身落在墙上"},
        {header, "W9\n", "缺少地形行"},
        {header, "W0E9\n", "RLE"},
        {header, "W-1E9\n", "RLE"},
        {header, "E9999999999999999\n", "RLE"},
        {header, "W8\n", "RLE"},
        {header, "W9E1\n", "RLE"},
        {header, "W1 E8\n", "RLE"},
        {header, "Q9\n", "RLE"}
    };
    char text[512];
    Game g = {0};
    remove(TEMP_MAP);
    CHECK(game_load(&g, TEMP_MAP, BASE, 0) != NULL && allocations == 0);
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        snprintf(text, sizeof text, "%s%s", cases[i].prefix, cases[i].data);
        write_text(TEMP_MAP, text);
        const char *error = game_load(&g, TEMP_MAP, BASE, 0);
        CHECK(error && strstr(error, cases[i].error) && allocations == 0 && !g.body && !g.terrain);
    }
    snprintf(text, sizeof text, "%s%s%s", header, rows, "extra");
    write_text(TEMP_MAP, text);
    CHECK(game_load(&g, TEMP_MAP, BASE, 0) != NULL && allocations == 0);
    write_text(TEMP_MAP, "SNAKE 1\r\n7 5 3 300\r\n3 D\r\n2 0 1 0 0 0\r\n3 0\r\n"
                         "E7\r\nE7\r\nE7\r\nE7\r\nE7\r\n \t\r\n");
    CHECK(game_load(&g, TEMP_MAP, BASE, 0) == NULL && g.food.cell == 3 && g.terrain[34] == '.');
    game_free(&g);
    remove(TEMP_MAP);
    for (fail_after = 0; fail_after < 2;) {
        int next = fail_after + 1;
        const char *error = game_load(&g, MAP_PATH, BASE, 0);
        CHECK(error && strstr(error, "内存不足") && allocations == 0 && !g.body && !g.terrain);
        fail_after = next;
    }
    fail_after = -1;
    for (int i = 0; i < 100; ++i) {
        g = start(BASE);
        CHECK(g.steps == 0 && g.score == 0 && g.food.cell == xy(&g, 5, 1) && g.length == 3);
        g.result = QUIT;
        game_free(&g);
        CHECK(allocations == 0);
    }
    puts("通过：LF/CRLF 地图、21 种错误数据、文件缺失、两处内存分配失败及 100 次分配释放。");
}

static void test_challenge(void)
{
    Game g = start(CHALLENGE);
    for (int x = 26; x <= 28; ++x) CHECK(g.terrain[xy(&g, x, 23)] == 'X');
    repeat(&g, -1, 2);
    CHECK(g.interval_ms == 280 && g.food.life == 10 && g.food.cell == xy(&g, 1, 1) && g.food.kind == BONUS);
    CHECK(!occupied(&g, g.food.cell, g.length) && g.terrain[g.food.cell] == '.');
    repeat(&g, -1, 21);
    repeat(&g, DOWN, 22);
    CHECK(g.result == OBSTACLE && g.steps == 45 && g.body[0] == xy(&g, 26, 22));
    game_free(&g);
    g = start(CHALLENGE);
    CHECK(g.terrain[xy(&g, 26, 23)] == 'X' && g.interval_ms == 300);
    win_route(&g);
    CHECK(g.result == GOAL && g.steps == 11 && g.length == 6 && g.eaten == 3 &&
          g.score == 40 && g.interval_ms == 240);
    game_free(&g);

    g = start(CHALLENGE);
    g.interval_ms = 110;
    repeat(&g, -1, 2);
    CHECK(g.interval_ms == 100);
    repeat(&g, -1, 2);
    repeat(&g, DOWN, 3);
    repeat(&g, LEFT, 3);
    game_step(&g, UP);
    CHECK(g.food.kind == BONUS && g.food.life == 1);
    game_step(&g, -1);
    CHECK(g.food.kind == NORMAL && g.food.life == 0 && g.steps == 12 &&
          g.food.cell == xy(&g, 1, 1) && g.score == 10 && g.eaten == 1 && g.length == 4);
    game_free(&g);
    puts("通过：挑战从 300 加速至 280 毫秒，下限 100 毫秒，吃 3 个得 40 分，特殊食物 10 步过期。");
    puts("通过：第 45 步撞 (26,23) 障碍，重开位置相同，绕行路线第 11 步获胜。");
}

static void test_random_and_full(void)
{
    int first = -1, width = 0;
    for (int i = 0; i < 2; ++i) {
        Game g = start(RANDOM);
        width = g.width;
        repeat(&g, -1, 2);
        CHECK(g.food.cell >= 0 && g.terrain[g.food.cell] == '.' &&
              !occupied(&g, g.food.cell, g.length));
        if (i == 0) first = g.food.cell;
        else CHECK(g.food.cell == first);
        game_free(&g);
    }
    for (int i = 0; i < 4; ++i) {
        Game g = start(i == 0 ? BASE : RANDOM);
        memset(g.terrain, '#', (size_t)g.width * (size_t)g.height);
        for (int j = 0; j < g.length; ++j) g.terrain[g.body[j]] = '.';
        int spare = xy(&g, 3, 3);
        g.food.cell = xy(&g, 4, 1);
        g.terrain[g.food.cell] = '.';
        if (i == 2) g.terrain[spare] = '.';
        if (i == 3) g.goal = 1;
        game_step(&g, -1);
        CHECK(g.eaten == 1 && g.length == 4);
        if (i == 2) CHECK(g.result == RUNNING && g.food.cell == spare);
        else CHECK(g.result == (i == 3 ? GOAL : FULL) && g.food.cell == -1);
        game_free(&g);
    }
    printf("通过：种子 42 两次补食都在 (%d,%d)，仅剩一格时命中，满场时结束。\n",
           first % width, first / width);
}

static void test_undo(void)
{
    Game g = start(UNDO);
    Snapshot *history = NULL;
    CHECK(!history_pop(&history, &g) && g.steps == 0 && g.food.cell == xy(&g, 5, 1));
    CHECK(history_push(&history, &g));
    game_step(&g, -1);
    CHECK(history_pop(&history, &g) && g.steps == 0 && g.body[0] == xy(&g, 3, 1) && g.body[2] == xy(&g, 1, 1));
    for (int i = 0; i < 2; ++i) {
        CHECK(history_push(&history, &g));
        game_step(&g, -1);
    }
    CHECK(g.length == 4 && g.score == 10 && g.food.cell == xy(&g, 1, 1));
    CHECK(history_pop(&history, &g) && g.steps == 1 && g.body[2] == xy(&g, 2, 1) &&
          g.food.cell == xy(&g, 5, 1) && g.direction == RIGHT && g.result == RUNNING &&
          g.eaten == 0 && g.score == 0 && g.length == 3);
    CHECK(history_pop(&history, &g) && g.steps == 0 && !history_pop(&history, &g));
    repeat(&g, -1, 2);
    CHECK(g.steps == 2 && g.body[0] == xy(&g, 5, 1) && g.score == 10 && g.food.cell == xy(&g, 1, 1));
    CHECK(history_push(&history, &g));
    game_step(&g, UP);
    CHECK(g.result == WALL && history_pop(&history, &g) && g.result == RUNNING && g.steps == 2);
    CHECK(history_push(&history, &g));
    history_free(history);
    game_free(&g);
    puts("通过：空撤销栈、普通移动、增长、连续撤销、再次前进和撤销碰撞。");
}

static void test_ranking(void)
{
    Ranking r;
    remove(TEMP_RANK);
    CHECK(ranking_load(&r, TEMP_RANK) && r.count == 0);
    int inputs[] = {10, 60, 40, 20, 50, 30, 0};
    for (size_t i = 0; i < sizeof inputs / sizeof *inputs; ++i)
        ranking_add(&r, (Score){inputs[i], inputs[i] / 10, 10 + i});
    CHECK(r.count == 5 && ranking_save(&r, TEMP_RANK));
    CHECK(ranking_load(&r, TEMP_RANK) && r.count == 5);
    for (int i = 0; i < r.count; ++i) CHECK(r.entries[i].score == 60 - i * 10);
    write_text(TEMP_RANK, "broken\n40 4 5\n-1 0 1\n30 3 9 extra\n18446744073709551616 0 1\n");
    CHECK(!ranking_load(&r, TEMP_RANK) && r.count == 1 && r.entries[0].score == 40);
    CHECK(!ranking_save(&r, TEMP_RANK "/unwritable"));
    remove(TEMP_RANK);
    puts("通过：首次保存及重读榜单 60/50/40/30/20，处理低分、坏行和写入错误。");
}

// 先保存再读回，逐步还原后还要比较实际蛇身和食物。
static void verify_replay(const Game *original, const Replay *record)
{
    Replay loaded = {0};
    CHECK(replay_save(record, TEMP_REPLAY));
    CHECK(replay_load(&loaded, TEMP_REPLAY) == NULL);
    CHECK(loaded.mode == record->mode && loaded.seed == record->seed);
    Game replayed = {0};
    CHECK(game_load(&replayed, MAP_PATH, loaded.mode, loaded.seed) == NULL);
    size_t turn = 0;
    int status;
    do status = replay_step(&loaded, &replayed, &turn); while (status > 0);
    CHECK(status == 0 && turn == record->count && replayed.food.cell == original->food.cell &&
          replayed.food.kind == original->food.kind && replayed.food.life == original->food.life &&
          replayed.length == original->length && replayed.steps == original->steps &&
          replayed.score == original->score && replayed.result == original->result &&
          !memcmp(replayed.body, original->body, (size_t)original->length * sizeof *original->body));
    game_free(&replayed);
    replay_free(&loaded);
}

static void test_replay(void)
{
    Replay r = {.mode = CHALLENGE, .seed = 42};
    Game g = start(CHALLENGE);
    win_route(&g);
    CHECK(replay_add(&r, 4, DOWN) && replay_add(&r, 5, LEFT) &&
          replay_add(&r, 10, UP) && replay_add(&r, 11, RIGHT));
    r.final = (Score){g.score, g.eaten, g.steps};
    r.length = g.length; r.result = g.result;
    verify_replay(&g, &r);
    replay_free(&r);
    game_free(&g);

    g = start(RANDOM);
    repeat(&g, -1, 2);
    game_step(&g, DOWN);
    g.result = QUIT;
    r = (Replay){.mode = RANDOM, .seed = 42, .final = {g.score, g.eaten, g.steps},
                 .length = g.length, .result = QUIT};
    CHECK(replay_add(&r, 3, DOWN));
    verify_replay(&g, &r);
    replay_free(&r);
    game_free(&g);

    g = start(BASE);
    g.result = QUIT;
    r = (Replay){.mode = BASE, .length = 3, .result = QUIT};
    verify_replay(&g, &r);
    game_free(&g);
    // 第四个菜单选项的内部编号是 3，保存和读取后必须仍是撤销模式。
    g = start(UNDO);
    game_step(&g, DOWN);
    g.result = QUIT;
    r = (Replay){.mode = UNDO, .final = {0, 0, 1}, .length = 3, .result = QUIT};
    CHECK(replay_add(&r, 1, DOWN));
    verify_replay(&g, &r);
    replay_free(&r);
    game_free(&g);
    write_text(TEMP_REPLAY, "SNAKE_REPLAY 1\n4 0\n0 0 0 3 7\n");
    CHECK(replay_load(&r, TEMP_REPLAY) != NULL);
    write_text(TEMP_REPLAY, "SNAKE_REPLAY 1\n0 0\n0 0 0 3 8\n");
    CHECK(replay_load(&r, TEMP_REPLAY) != NULL);
    write_text(TEMP_REPLAY, "");
    CHECK(replay_load(&r, TEMP_REPLAY) != NULL);
    write_text(TEMP_REPLAY, "SNAKE_REPLAY 1\n0 0\n5 10 1 4 1\n4 0\n4 1\n");
    CHECK(replay_load(&r, TEMP_REPLAY) != NULL && !r.turns);
    write_text(TEMP_REPLAY, "SNAKE_REPLAY 1\n0 0\n1 0 0 3 7\n1 3\n");
    CHECK(replay_load(&r, TEMP_REPLAY) == NULL);
    g = start(BASE);
    size_t turn = 0;
    CHECK(replay_step(&r, &g, &turn) == -1);    /* a recorded reversal is inconsistent */
    replay_free(&r);
    game_free(&g);
    remove(TEMP_REPLAY);
    CHECK(replay_load(&r, TEMP_REPLAY) != NULL);
    puts("通过：挑战胜利、种子 42、零步退出回放，处理空文件、文件缺失和非法转向。");
}

int main(void)
{
    (void)console_init();
    test_classic();
    test_collisions();
    test_maps();
    test_challenge();
    test_random_and_full();
    test_undo();
    test_ranking();
    test_replay();
    CHECK(allocations == 0);
    puts("全部核心测试通过。");
}
