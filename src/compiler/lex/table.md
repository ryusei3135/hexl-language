# 使い方の例
```c
int main(void)
{
    /* 使用例 */
    const char *s = "Hi 42!\n";
    for (const char *p = s; *p; p++) {
        if (*p == '\n')
            printf("'\\n' -> %s\n", CT_NAME[char_type(*p)]);
        else
            printf("'%c'  -> %s\n", *p, CT_NAME[char_type(*p)]);
    }

    /* <ctype.h> との整合性チェック */
    int errors = 0;
    for (int c = 0; c < 128; c++) {
        enum CharType t = char_type(c);
        if (!!isalpha(c) != (t == CT_ALPHA))  errors++;
        if (!!isdigit(c) != (t == CT_NUMBER)) errors++;
        if (!!ispunct(c) != (t == CT_SYMBOL)) errors++;
    }
    printf("ctype check: %s\n", errors ? "MISMATCH" : "OK");
    return errors != 0;
}
```