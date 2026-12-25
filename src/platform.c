#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <conio.h> // 提供 _getch 与 _kbhit。
#include <ctype.h> // 提供 toupper，把英文字母转成大写。
#include <stdio.h>
#include <stdlib.h> // 提供 atexit，允许登记程序正常退出时要调用的函数
#include "platform.h"

static HANDLE output;
static CONSOLE_CURSOR_INFO cursor;
static UINT output_code_page;

static void restore_console(void)
{
    SetConsoleCursorInfo(output, &cursor); // 把原先保留的光标信息地址交给 Windows，请它恢复光标
    SetConsoleOutputCP(output_code_page); // 把输出代码页也切回游戏启动前的值。
}

int console_init(void)
{
    DWORD mode;
    output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!GetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), &mode) ||
        !GetConsoleCursorInfo(output, &cursor)) return 0;
    // 先保存旧设置，正常退出时由 restore_console 恢复光标和编码。
    output_code_page = GetConsoleOutputCP();
    if (atexit(restore_console) != 0 || !SetConsoleOutputCP(CP_UTF8)) return 0;
    // 隐藏闪烁的光标，但保留 cursor 中的原始设置。
    CONSOLE_CURSOR_INFO hidden = cursor;
    hidden.bVisible = FALSE;
    SetConsoleCursorInfo(output, &hidden);
    return 1;
}

void console_home(void)
{
    fflush(stdout);
    // 先刷新旧文字，再把输出位置移回左上角，下一帧就能覆盖上一帧。
    SetConsoleCursorPosition(output, (COORD){0, 0});
}

void console_clear(void)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    DWORD written;
    console_home();
    if (GetConsoleScreenBufferInfo(output, &info))
        FillConsoleOutputCharacterA(output, ' ', (DWORD)info.dwSize.X * (DWORD)info.dwSize.Y,
                                    (COORD){0, 0}, &written);
}

void console_erase_line_tail(void)
{
    CONSOLE_SCREEN_BUFFER_INFO info;
    DWORD written;
    fflush(stdout);
    if (GetConsoleScreenBufferInfo(output, &info))
        // 短提示覆盖长提示时，用空格清掉光标到行尾之间的旧字。
        FillConsoleOutputCharacterW(output, L' ', (DWORD)(info.dwSize.X - info.dwCursorPosition.X),
                                    info.dwCursorPosition, &written);
}

int read_key(void)
{ // read_key 在这里负责读取一个键。单独直接调用时，没按键便会等在下一行。
    int key = _getch(); // _getch() 直接从控制台读取按键
    if (key == 0 || key == 224) {
        (void)_getch();
        return 0;
    } // 某些特殊键第一次读取会给出 0 或 224，表示后面还有一个键码，例如方向键。再读一次，把后续键码取走
    return toupper((unsigned char)key);
} // 先转为 unsigned char，保证传给 toupper 的字符值合适。小写 s 变成大写 S，数字键保持不变

int poll_key(void) { return _kbhit() ? read_key() : 0; } // _kbhit() 先看是否有按键等待
unsigned long long clock_ms(void) { return GetTickCount64(); }
void wait_input(void) { Sleep(5); } // 请求短暂休眠约 5 毫秒，避免不停空转。
int replace_file(const char *source, const char *destination)
{
    return MoveFileExA(source, destination, MOVEFILE_REPLACE_EXISTING) != 0;
} // MoveFileEx 是一个用于移动文件或目录的函数，让 Windows 用临时文件替换同名旧文件。
