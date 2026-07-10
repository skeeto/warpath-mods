#include <stdint.h>

static uint16_t hash(uint8_t const *code10)
{
    static int16_t table[10] = {11, 17, 19, 23, 15, 27, 3, 101, 7, 312};
    uint32_t esi = 0x3e1d;
    for (int i = 0; i < 10; i++) {
        uint32_t ch = code10[i] & 0x7f;
        esi ^= ch * esi;
        esi += ch << i;
        esi -= table[i] + (int32_t)esi % 100;
    }
    esi &= 0x7fffffff;
    return (int32_t)esi % 0xff2f;
}

static uint16_t generate(int32_t serial)
{
    uint8_t name[11];
    name[0] = 'W';
    name[1] = 'P';
    name[2] = '0' + (serial / 10000000) % 10;
    name[3] = '0' + (serial /  1000000) % 10;
    name[4] = '0' + (serial /   100000) % 10;
    name[5] = '0' + (serial /    10000) % 10;
    name[6] = '0' + (serial /     1000) % 10;
    name[7] = '0' + (serial /      100) % 10;
    name[8] = '0' + (serial /       10) % 10;
    name[9] = '0' + (serial /        1)% 10;
    return hash(name);
}


#if __wasm__
// $ clang --target=wasm32 -Oz -s -nostdlib -Wl,--no-entry serial_gen.c
[[clang::export_name("generate")]]
uint16_t wasm_generate(int32_t n)
{
    return generate(n);
}

#elif TEST
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        int32_t serial = atoi(argv[i]);
        printf("WP%08d%04X\n", serial, generate(serial));
    }
    return 0;
}
#endif
