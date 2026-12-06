// shmread.cpp —— 直接读 Local\OrbiRuntime，打印原始字段

#include "shared/OrbiSharedState.h"

#include <windows.h>
#include <cstdio>

using namespace orbi::core;

int main()
{
    SetConsoleOutputCP(CP_UTF8);

    printf("sizeof(OrbiSharedState) = %zu\n", sizeof(OrbiSharedState));

    SharedStateReader r;
    if (!r.open()) {
        printf("[x] 打不开 Local\\OrbiRuntime —— 主程序没在跑？\n");
        return 1;
    }

    printf("[ok] 已连接，采样 12 次（每次 500ms）\n\n");
    printf("%-6s %-8s %-6s %s\n", "seq", "flags", "rate", "axis[6]");

    for (int i = 0; i < 12; ++i) {
        OrbiSharedState s;
        if (r.read(s)) {
            printf("%-6u 0x%-6X %-6u %.3f %.3f %.3f %.3f %.3f %.3f\n",
                   s.seq, s.flags, s.rateHz,
                   s.axis[0], s.axis[1], s.axis[2],
                   s.axis[3], s.axis[4], s.axis[5]);
        } else {
            printf("read failed\n");
        }
        Sleep(500);
    }

    printf("\n设备名: ");
    {
        OrbiSharedState s;
        if (r.read(s))
            printf("%.64s\n", s.deviceName);
    }
    return 0;
}
