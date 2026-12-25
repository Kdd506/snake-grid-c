#ifndef PLATFORM_H
#define PLATFORM_H

int console_init(void);
void console_clear(void); // 清空整个控制台
void console_home(void); // 把下一次输出的位置移到左上角。每画一帧先回到原点，就能覆盖上一帧
void console_erase_line_tail(void); // 清理本行旧提示多出来的字。
int read_key(void); // 等按键，菜单和结算时使用。
int poll_key(void); // 没有按键时立刻返回 0，让游戏继续计时。
unsigned long long clock_ms(void); // 读取毫秒数，和下一步的到期时间比较。
void wait_input(void); // 让程序短暂休息
int replace_file(const char *source, const char *destination);
// 传两个文件名，先是准备好的临时文件，再是正式文件。返回值告诉调用者替换是否成功
#endif
