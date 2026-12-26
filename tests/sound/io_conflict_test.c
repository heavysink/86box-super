/* Exercise the actual port list, including devices mapped after the SCC-1. */
#include <stdint.h>
#include <stdlib.h>
#include <86box/io.h>

static int warnings;

static void
warn(uint16_t base)
{
    if (base != 0x334)
        abort();
    warnings++;
}

static uint8_t
read_byte(uint16_t port, void *priv)
{
    return 0xff;
}

/* Every call maps a device of its own: io.c keeps a repeated handler only once. */
static void *
map(uint16_t base, uint16_t size)
{
    static uintptr_t device;

    io_sethandler(base, size, read_byte, NULL, NULL, NULL, NULL, NULL, (void *) ++device);
    return (void *) device;
}

int
main(void)
{
    io_init();
    map(0x334, 2);
    io_watch_conflict(0x334, 2, warn);
    void *trap = io_trap_add(NULL, NULL);
    io_trap_remap(trap, 1, 0x334, 2);
    map(0x332, 2);
    map(0x336, 2);
    map(0x336, 2);
    if (warnings)
        return 1;
    map(0x334, 4);
    map(0x334, 2);
    if (warnings != 1)
        return 2;
    io_trap_remove(trap);

    io_init();
    map(0x335, 1);
    map(0x334, 2);
    io_watch_conflict(0x334, 2, warn);
    if (warnings != 2)
        return 3;

    io_init();
    map(0x334, 2);
    void *other = map(0x330, 2);
    io_watch_conflict(0x334, 2, warn);
    io_removehandler(0x330, 2, read_byte, NULL, NULL, NULL, NULL, NULL, other);
    map(0x335, 2);
    if (warnings != 3)
        return 4;

    io_init();
    map(0x334, 2);
    io_watch_conflict(0x334, 2, warn);
    io_init();
    map(0x334, 2);
    map(0x334, 2);
    io_init();
    return warnings != 3;
}
