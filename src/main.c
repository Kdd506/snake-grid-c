#include "extras.h"
#include "platform.h"
#include <limits.h>
#include <stdio.h>

#define RANK_PATH "scores.txt"
#define REPLAY_PATH "replay.txt"

enum { SUMMARY_SIZE = 128 };

// 名称的排列顺序和 game.h 里的 Mode、Result 编号保持一致。
static const char *const mode_names[] = {"基础模式", "挑战模式", "随机食物", "撤销模式"};
static const char *const results[] = {
    "进行中", "撞墙", "越出地图", "撞到蛇身", "撞到障碍物",
    "达标获胜", "占满地图", "主动退出"
};

static Score score_of(const Game *g) { return (Score){g->score, g->eaten, g->steps}; }

// 每帧回到屏幕左上角，依次画状态栏、地图和操作提示。
static void draw(const Game *g, const char *status)
{
    console_home();
    printf("%d×%d  %s  分数 %3d", g->width, g->height, mode_names[g->mode], g->score);
    if (g->mode != CHALLENGE) printf("/%-3d", 10 * g->goal);
    printf("  吃食 %2d/%-2d  蛇长 %3d  %4d 毫秒/步\n",
           g->eaten, g->goal, g->length, g->interval_ms);
    for (int i = 0; i < g->width * g->height; ++i) {
        // 先取地形，再用蛇头、食物或蛇身覆盖显示字符，原地形不变。
        char c = g->terrain[i];
        if (i == g->body[0]) c = 'H';
        else if (i == g->food.cell) c = g->food.kind == BONUS ? '+' : '*';
        else if (occupied(g, i, g->length)) c = 'o';
        putchar(c);
        // 格号从 0 开始，每输出 width 个字符换一行。
        if ((i + 1) % g->width == 0) putchar('\n');
    }
    fputs(status, stdout);
    console_erase_line_tail();
    putchar('\n');
    fflush(stdout);
}

static int undo_step(Game *g, Snapshot **history, Replay *record)
{
    if (!history_pop(history, g)) {
        draw(g, "没有可撤销的步骤。");
        return 0;
    }
    // 撤销后，回放中超过当前步数的转向也要去掉。
    while (record->count && record->turns[record->count - 1].step > g->steps) --record->count;
    draw(g, "已撤销一步。");
    return 1;
}

static void play(Game *g, Snapshot **history, Replay *record, int *record_ok)
{
    const char *controls = g->mode == UNDO ? "WASD 转向 | U 撤销 | P 暂停 | Q 返回菜单"
                         : "WASD 转向 | P 暂停 | Q 返回菜单";
    // request 为 -1 表示沿原方向走，0 已经表示向上。
    int paused = 0, request = -1;
    // due 表示下一步的到期时刻。等待期间可以反复读键。
    unsigned long long due = clock_ms() + (unsigned)g->interval_ms;
    draw(g, controls);
    while (g->result == RUNNING) {
        int key;
        // 有按键就逐个处理，没按键时继续往下检查时间。
        while ((key = poll_key()) != 0) {
            if (key == 'Q') {
                g->result = QUIT;
                return;
            }
            if (key == 'P') {
                // 暂停和继续都清掉之前的转向，重新安排下一步时间。
                paused = !paused;
                request = -1;
                due = clock_ms() + (unsigned)g->interval_ms;
                draw(g, paused ? "已暂停。P 继续 | Q 返回菜单" : controls);
            } else if (key == 'U' && g->mode == UNDO) {
                if (undo_step(g, history, record)) {
                    request = -1;
                    due = clock_ms() + (unsigned)g->interval_ms;
                }
            } else if (!paused && request < 0) {
                // 每步只保留第一次合法转向，防止快速连按导致直接掉头。
                int direction = key_direction(key);
                if (can_turn(g->direction, direction)) request = direction;
            }
        }
        if (!paused && clock_ms() >= due) {
            // 移动前先保存局面，这样刚发生碰撞也能撤销。
            if (g->mode == UNDO && !history_push(history, g)) {
                paused = 1;
                request = -1;
                draw(g, "内存不足，已暂停。U 撤销 | P 重试 | Q 返回菜单");
                continue;
            }
            // 此时本步还没执行，回放中的步号要比当前步数大 1。
            if (*record_ok && can_turn(g->direction, request))
                *record_ok = replay_add(record, g->steps + 1, request);
            // 真正移动一格，计分和碰撞处理都在 game.c 中完成。
            game_step(g, request);
            request = -1;
            due += (unsigned)g->interval_ms;
            unsigned long long now = clock_ms();
            // 若绘制或调试耗时过长，从现在重新计时，避免连续跳好几格。
            if (due <= now) due = now + (unsigned)g->interval_ms;
            draw(g, controls);
        }
        wait_input();
    }
}

static void notice(const char *path, const char *error)
{
    console_clear();
    printf("文件 %s：%s\n\n按 M 返回菜单。\n", path, error);
    fflush(stdout);
    while (read_key() != 'M') {}
}

static void summary(char *line, size_t size, const Game *g)
{
    snprintf(line, size, "%s | 得分 %d | 吃食 %d | 步数 %llu",
             results[g->result], g->score, g->eaten, g->steps);
}

// 每次重开都加载同一张地图。结算时若选择撤销，则回到原局继续。
static void run(Mode mode, unsigned seed, Ranking *ranking, char last[SUMMARY_SIZE], const char **warning)
{
    int action;
    do {
        Game g = {0};
        const char *error = game_load(&g, MAP_PATH, mode, seed);
        if (error) {
            notice(MAP_PATH, error);
            return;
        }
        // 刚开始没有可撤销的步骤，快照栈为空。
        Snapshot *history = NULL;
        Replay record = {.mode = mode, .seed = seed};
        int record_ok = 1;
        console_clear();
        for (;;) {
            play(&g, &history, &record, &record_ok);
            summary(last, SUMMARY_SIZE, &g);
            if (g.result == QUIT) {
                action = 'M';
                break;
            }
            draw(&g, last);
            puts(mode == UNDO ? "R 重开 | M 返回菜单 | U 撤销" : "R 重开 | M 返回菜单");
            fflush(stdout);
            do action = read_key(); while (action != 'M' && action != 'Q' && action != 'R' &&
                                          !(mode == UNDO && action == 'U'));
            if (action != 'U') break;
            console_clear();
            undo_step(&g, &history, &record);
        }
        // 确定结束本局后再保存，避免把已撤销的结算结果记入排行榜。
        record.final = score_of(&g);
        record.length = g.length;
        record.result = g.result;
        ranking_add(ranking, record.final);
        int rank_saved = ranking_save(ranking, RANK_PATH);
        int replay_saved = record_ok && replay_save(&record, REPLAY_PATH);
        *warning = rank_saved && replay_saved ? "" : !rank_saved && !replay_saved
                   ? "成绩和回放均保存失败。" : rank_saved
                   ? "回放保存失败。" : "成绩保存失败。";
        // 先释放历史和转向数组，再释放地形与蛇身。
        history_free(history);
        replay_free(&record);
        game_free(&g);
    } while (action == 'R');
}

static void watch_replay(void)
{
    Replay r = {0};
    Game g = {0};
    const char *error = replay_load(&r, REPLAY_PATH);
    if (error) {
        notice(REPLAY_PATH, error);
        return;
    }
    // 用保存的模式和种子重建开局，再按记录逐步推进。
    error = game_load(&g, MAP_PATH, r.mode, r.seed);
    if (error) {
        notice(MAP_PATH, error);
    } else {
        size_t turn = 0;
        int status = 1;
        unsigned long long due = clock_ms() + (unsigned)g.interval_ms;
        console_clear();
        while (status > 0) {
            draw(&g, "正在回放 | Q 返回菜单");
            while (g.steps < r.final.steps && g.result == RUNNING && clock_ms() < due) {
                if (poll_key() == 'Q') goto done;
                wait_input();
            }
            // 返回 1 继续播放，0 说明核对成功，负数表示记录不一致。
            status = replay_step(&r, &g, &turn);
            due = clock_ms() + (unsigned)g.interval_ms;
        }
        char line[SUMMARY_SIZE];
        summary(line, sizeof line, &g);
        draw(&g, line);
        puts(status == 0 ? "回放核对通过。按 M 返回菜单。"
                         : "回放结果与记录不一致。按 M 返回菜单。");
        fflush(stdout);
        while (read_key() != 'M') {}
    }
done:
    game_free(&g);
    replay_free(&r);
}

static int choose_seed(unsigned *seed)
{
    unsigned value = 0, digits = 0;
    console_clear();
    printf("种子范围 0 到 %u，当前种子 %u。\n"
           "数字输入 | 退格删除 | F 开始 | Esc 返回\n"
           "直接按 F 使用当前种子。\n> ", UINT_MAX, *seed);
    fflush(stdout);
    for (;;) {
        int key = read_key();
        if (key == 27) return 0;
        if (key == 'F') {
            // 直接按 F 时保留原种子，输入过数字才用新值替换。
            if (digits) *seed = value;
            return 1;
        }
        if (key == '\b' && digits) {
            --digits;
            // 整数除以 10 去掉最后一位，再把屏幕上的那一位擦掉。
            value /= 10;
            fputs("\b \b", stdout);
        } else if (key >= '0' && key <= '9' && digits < 10) {
            unsigned digit = (unsigned)(key - '0');
            // 先检查乘 10 再加一位是否超出 unsigned 的范围。
            if (value <= (UINT_MAX - digit) / 10) {
                value = 10 * value + digit;
                ++digits;
                putchar(key);
            }
        }
        fflush(stdout);
    }
}

int main(void)
{
    if (!console_init()) {
        fputs("请在 Windows 控制台中运行贪吃蛇。\n", stderr);
        return 1;
    }
    // 启动时只读一次排行榜，每局结算后更新内存并写回文件。
    Ranking ranking;
    const char *warning = ranking_load(&ranking, RANK_PATH) ? "" : "部分成绩读取失败。";
    char last[SUMMARY_SIZE] = "";
    unsigned seed = 12345;
    for (;;) {
        console_clear();
        puts("贪吃蛇\n\n1 基础模式\n2 挑战模式\n3 随机食物\n4 撤销模式\n"
             "V 回放最近一局\nQ 退出游戏\n\n排行榜前五名");
        if (!ranking.count) puts("暂无成绩。");
        for (int i = 0; i < ranking.count; ++i) {
            Score e = ranking.entries[i];
            printf("%d. %3d 分  |  吃食 %2d  |  步数 %llu\n", i + 1, e.score, e.eaten, e.steps);
        }
        if (*last) printf("\n上局：%s\n", last);
        if (*warning) puts(warning);
        fflush(stdout);
        int key = read_key();
        if (key == 'Q') return 0;
        if (key == 'V') watch_replay();
        if (key < '1' || key >= '1' + MODE_COUNT) continue;
        // 菜单从字符 1 开始，枚举从整数 0 开始，二者相减得到模式编号。
        Mode mode = (Mode)(key - '1');
        if (mode == RANDOM && !choose_seed(&seed)) continue;
        run(mode, mode == RANDOM ? seed : 0, &ranking, last, &warning);
    }
}
