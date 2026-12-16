#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* 默认指向提交包中的修复后代码；编译时可用 -DSTORE_SOURCE=... 切换到修复前版本。 */
#ifndef STORE_SOURCE
#define STORE_SOURCE "../../project/code/store.c"
#endif

#include STORE_SOURCE

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    int fen;
    char money[64];
    char text[128];
    int value;
    size_t length;

    if (size < 4) return 0;
    memcpy(&fen, data, sizeof(fen));
    format_money(fen, money, sizeof(money));

    length = size - 4;
    if (length > sizeof(text) - 1) length = sizeof(text) - 1;
    memcpy(text, data + 4, length);
    text[length] = '\0';
    app_parse_int(text, -10000, 10000, &value);
    return 0;
}
