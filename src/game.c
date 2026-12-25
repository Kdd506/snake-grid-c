#include "game.h" // 按项目头文件查找
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SNAKE_TEST // 只有编译时定义了 SNAKE_TEST 才保留下面这段
void *test_malloc(size_t size);
void test_free(void *ptr);
#define malloc test_malloc // 此后源码中写 malloc 的地方会在预处理时换成 test_malloc，便于测试内存不足的分支
#define free test_free
#endif

int key_direction(int key)
{
    const char *keys = "WDSA";
    const char *turn = key > 0 && key <= UCHAR_MAX ? strchr(keys, toupper(key)) : NULL;
    return turn ? (int)(turn - keys) : -1;
} // keys 指向字符串开头。按下标看，0 是 W，1 是 D，2 是 S，3 是 A，顺序与 Direction 一致。

int can_turn(Direction current, int request) // 询问能否改变方向。
{
    return request >= UP && request <= LEFT && request != (int)current &&
           (request + 2) % 4 != (int)current; // 同向按键无需处理，相反方向相差 2，不能直接掉头。
}

int next_cell(const Game *g, int cell, Direction direction) // 输入局面地址、出发格号和方向
{
    static const int dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
    int x = (cell % g->width) + dx[direction], y = (cell / g->width )+ dy[direction]; // 下一步的位置
    return ((x < 0 || x >= g->width || y < 0 || y >= g->height )? -1 :( y * g->width + x));
}

int occupied(const Game *g, int cell, int length) // 查前 length 节中有没有 cell
{
    for (int i = 0; i < length; ++i)
        if (g->body[i] == cell) return 1;
    return 0;
}

static int spawn_food(Game *g, FoodKind kind) // 食物刷新的函数
{
    int cells[MAX_WIDTH * MAX_HEIGHT], count = 0;
    g->food = (Food){-1, 0, NORMAL}; // 即使没找到空位，也不会保留旧食物
    for (int i = 0; i < g->width * g->height; ++i) {
        if (g->terrain[i] != '.' || occupied(g, i, g->length)) continue;
        cells[count++] = i;
        if (g->mode != RANDOM) break; // 除随机模式外，找到了第一个空位就 break 跳出循环。随机模式会收集全部可用格
    }
    if (count == 0) return 0;
    int index = g->mode == RANDOM ? rand() % count : 0;
    g->food = (Food){cells[index], kind == BONUS ? 10 : 0, kind}; // 用选中的格号、寿命和种类构造食物。奖励食物给 10 步寿命，普通食物用 0
    return 1; // 返回 1 表示放置成功。真正的食物信息已经写进 g->food
}

void game_step(Game *g, int request)
{
    if (g->result != RUNNING) return; // 如果已经不是 RUNNING，直接 return 退出这个 void 函数。后面的步数、分数和身体都不会变化
    if (can_turn(g->direction, request)) g->direction = (Direction)request; // 调用 can_turn。只有通过检查才把 request 转成 Direction 写入。忽略无效请求时保留原方向。
    ++g->steps;                      // 前置 ++ 把步数加一。它写在碰撞检查之前，所以即便这一步撞墙或障碍物也会计数。
    int cell = next_cell(g, g->body[0], g->direction);
    int grow = cell >= 0 && cell == g->food.cell; // grow 是 0 或 1。新格有效且等于食物格才是 1
    if (cell < 0) g->result = EDGE; // 返回负数说明走出地图，记为 EDGE，下面同理
    else if (g->terrain[cell] == '#') g->result = WALL;
    else if (g->terrain[cell] == 'X') g->result = OBSTACLE;
    // 不增长时尾格马上就空出来，只检查前 length - 1 节。增长时要检查全部。
    else if (occupied(g, cell, g->length - !grow)) g->result = BODY;
    if (g->result != RUNNING) return;

    g->length += grow;
    // 把原来的前几节向后移一位。源和目标有重叠，使用 memmove。
    memmove(g->body + 1, g->body, (size_t)(g->length - 1) * sizeof *g->body); // 依次接收目的地址、来源地址、字节数
    g->body[0] = cell;
    if (grow) {
        ++g->eaten;
        g->score += g->food.kind == BONUS ? 20 : 10;
        if (g->mode == CHALLENGE && g->interval_ms > 100) {
            // 满足挑战模式和间隔大于 100 毫秒，才执行下面的加速
            g->interval_ms -= 20;
            if (g->interval_ms < 100) g->interval_ms = 100;
        }
        g->food = (Food){-1, 0, NORMAL};
        if (g->eaten >= g->goal) g->result = GOAL;
        // 还没达标才生成下一份。挑战模式吃到奇数份后生成奖励食物。
        else if (!spawn_food(g, g->mode == CHALLENGE && g->eaten % 2 ? BONUS : NORMAL))
            g->result = FULL; // 没有空地可放食物时，按满图获胜处理。
    } else if (g->food.kind == BONUS && --g->food.life == 0) {
        // 没吃、且是奖励食物时才先减寿命再检查是否变 0
        spawn_food(g, NORMAL); // 倒计时到 0，就重新找空位放普通食物
    }
}

void game_free(Game *g)
{
    free(g->terrain); // 归还地形内存
    free(g->body); // 归还蛇身数组
    *g = (Game){0}; // *g 表示地址指向的整个对象。用零初始化的新 Game 覆盖它
}

// 每次只预读一个字符，防止缺失的字段被下一行的数字补上。
typedef struct { FILE *file; int ch; } Input;
// Input 同时保存打开的文件和当前字符。
static void advance(Input *in) { in->ch = fgetc(in->file); }

static int spaces(Input *in)
{
    int found = in->ch == ' ' || in->ch == '\t';
    while (in->ch == ' ' || in->ch == '\t') advance(in);
    return found;
} // 跳过并检测输入流中的空白字符（空格和制表符）

static int end_line(Input *in)
{
    spaces(in);
    if (in->ch == EOF) return 1; // 已经到文件末尾也允许本行结束
    if (in->ch == '\r') advance(in);
    if (in->ch != '\n') return 0; // 返回 0 表示行尾不合法
    advance(in);
    return 1;
}

static int number(Input *in, int min, int max)
{
    if (!isdigit(in->ch)) return -1; // 判断是不是数字
    int value = 0;
    do {
        value = 10 * value + in->ch - '0'; // 字符相减得到数值
        if (value > max) return -1;
        advance(in);
    } while (isdigit(in->ch));
    return value >= min ? value : -1; // 达到下限就交出结果
}

static int cell_number(Input *in, const Game *g)
{
    int x = number(in, 0, g->width - 1);
    if (x < 0 || !spaces(in)) return -1;
    // 如果 x 错了或横纵坐标之间没有空白，就失败。|| 在左侧已经为真时不会再执行 spaces。
    int y = number(in, 0, g->height - 1);
    return y < 0 ? -1 : y * g->width + x; // y 有错就返回 −1。否则算 y×宽+x
}

static int decode_row(Input *in, char *row, int width)
{ // row 是当前行开头的地址，用符号加次数表示连续相同的格子。
    for (int x = 0; x < width;) {
        int kind = in->ch;
        if (kind != 'E' && kind != 'W') return 0;
        advance(in); // 越过字母，准备读取它后面的次数。
        int count = number(in, 1, width - x); // 次数最小 1，最大只到本行剩余格数。
        if (count < 0) return 0; // number 返回负数表示次数缺失或越界，这一行解码失败。
        // 例如 W1E28W1 分三次填入一面墙、28 格空地和一面墙。
        memset(row + x, kind == 'E' ? '.' : '#', (size_t)count);
        x += count;
    }
    return end_line(in);
}

static const char *read_map(Game *g, FILE *file)
{
    Input in = {file, fgetc(file)};
    for (const char *p = "SNAKE 1"; *p; ++p, advance(&in))
        // *p 取当前字符，遇到字符串末尾的零就停
        if (in.ch != *p) return "版本首行必须为 SNAKE 1";
    if (!end_line(&in)) return "版本行含有多余字段";

    spaces(&in);
    g->width = number(&in, 7, MAX_WIDTH);
    g->height = spaces(&in) ? number(&in, 5, MAX_HEIGHT) : -1;
    g->goal = spaces(&in) ? number(&in, 1, MAX_GOAL) : -1;
    g->start_ms = spaces(&in) ? number(&in, 100, 1000) : -1;
    if (g->width < 0 || g->height < 0 || g->goal < 0 || g->start_ms < 0 || !end_line(&in))
        return "宽度、高度、目标吃食数或时间间隔无效";
    g->interval_ms = g->start_ms;

    int size = g->width * g->height;
    spaces(&in);
    g->length = number(&in, 3, size - 1);
    int dir = spaces(&in) && isupper(in.ch) ? key_direction(in.ch) : -1;
    if (g->length < 0 || dir < 0) return "初始蛇长或方向无效";
    g->direction = (Direction)dir;
    advance(&in);
    if (!end_line(&in)) return "方向行含有多余字段";
    g->terrain = malloc((size_t)size);
    if (!g->terrain) return "内存不足，无法分配地图";
    g->body = malloc((size_t)size * sizeof *g->body); // 预留蛇身空间
    if (!g->body) return "内存不足，无法分配蛇身";

    spaces(&in);
    for (int i = 0; i < g->length; ++i) {
        if (i && !spaces(&in)) return "蛇身坐标不足";
        int cell = cell_number(&in, g);
        if (cell < 0 || occupied(g, cell, i)) return "蛇身坐标无效或重复";
        if (i) {
            // 相邻两节必须只在横向或纵向相差一格，不能斜着相连。
            int prev = g->body[i - 1];
            if (abs(prev % g->width - cell % g->width) +
                abs(prev / g->width - cell / g->width) != 1) return "蛇身不连续";
        }
        g->body[i] = cell;
    }
    if (!end_line(&in)) return "蛇身坐标过多";
    // 从蛇颈沿初始方向走一格，应该正好到达蛇头。
    if (next_cell(g, g->body[1], g->direction) != g->body[0])
        return "初始方向与蛇头和蛇颈的位置不符";
    spaces(&in); // 略过第五行开头的空白，准备读食物坐标
    g->food.cell = cell_number(&in, g);
    if (g->food.cell < 0 || occupied(g, g->food.cell, g->length) || !end_line(&in))
        return "食物坐标无效或食物落在蛇身上"; // 依次检查坐标、是否和蛇重叠、这一行是否正确结束。
    for (int y = 0; y < g->height; ++y)
        if (!decode_row(&in, g->terrain + y * g->width, g->width))
            return "缺少地形行或 RLE 压缩格式错误";
    while (isspace(in.ch)) advance(&in);
    if (in.ch != EOF || ferror(file)) return "文件末尾存在多余数据或读取错误";
    // 还有非空白内容，或文件读出了错，都不能把这份地图当成有效输入
    if (g->terrain[g->food.cell] != '.') return "食物落在墙上";
    for (int i = 0; i < g->length; ++i)
        if (g->terrain[g->body[i]] != '.') return "蛇身落在墙上";
    return NULL;
}

const char *game_load(Game *g, const char *path, Mode mode, unsigned seed)
{
    FILE *file = fopen(path, "rb");
    if (!file) return "无法打开文件";
    const char *error = read_map(g, file);
    fclose(file);
    g->mode = mode;
    if (!error && mode == CHALLENGE) {
        int added = 0;
        for (int i = g->width * g->height - 1; i >= 0 && added < 3; --i) {
            if (g->terrain[i] != '.' || i == g->food.cell || occupied(g, i, g->length)) continue;
            g->terrain[i] = 'X'; // 不是空地、是食物、被蛇占据，三种情况任意一个成立就跳过。
            ++added;
        }
        if (added < 3) error = "挑战模式需要至少三个额外空格";
    } // !error 表示没有错误。还必须选了挑战模式，才额外布置障碍
    // 读到一半出错时，也要释放已经申请成功的内存。
    if (error) game_free(g);
    else if (mode == RANDOM) srand(seed);
    return error;
}
