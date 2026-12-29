/* Exercise the production registration, removal and input dispatch helpers. */
#include "../../src/sound/midi.c"

static unsigned checks, failures;
#define CHECK(expr)                                                    \
    do {                                                               \
        checks++;                                                      \
        if (!(expr)) {                                                 \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
            failures++;                                                \
        }                                                              \
    } while (0)

typedef struct {
    unsigned messages, sysex;
    int in_sysex;
} receiver_t;

void
fatal(const char *fmt, ...)
{
    (void) fmt;
    abort();
}
const device_t opl4_midi_device = { 0 };
uint64_t tsc, TIMER_USEC = 1ULL << 32;
void (pclog)(const char *fmt, ...) { (void) fmt; }
void timer_add(UNUSED(pc_timer_t *t), UNUSED(void (*cb)(void *)), UNUSED(void *priv), UNUSED(int start)) { abort(); }
void timer_disable(pc_timer_t *t) { t->flags &= ~TIMER_ENABLED; }
void timer_enable(pc_timer_t *t) { t->flags |= TIMER_ENABLED; }
static double now_us, due_us;
void
timer_on_auto(pc_timer_t *t, double period)
{
    CHECK(period > 0.0);
    due_us = now_us + period;
    timer_enable(t);
}
void timer_stop(UNUSED(pc_timer_t *t)) { abort(); }
const device_t device_none = { .name = "None", .internal_name = "none" };
int
device_available(const device_t *dev)
{
    (void) dev;
    abort();
}
void *
device_add(const device_t *dev)
{
    (void) dev;
    abort();
}
void
device_close(const device_t *dev)
{
    (void) dev;
    abort();
}
const char *
device_get_internal_name(const device_t *dev)
{
    (void) dev;
    abort();
}
void
sound_output_close(void)
{
    abort();
}
void
sound_output_init(void)
{
    abort();
}
uint32_t
plat_get_ticks(void)
{
    return 0;
}
void
plat_delay_ms(uint32_t delay)
{
    (void) delay;
    abort();
}
static int
room(void *priv)
{
    (void) priv;
    return 1024;
}
static int
other_room(void *priv)
{
    (void) priv;
    return 1024;
}
static void
receive(void *priv, uint8_t *msg, uint32_t len)
{
    receiver_t *r = priv;
    CHECK(len == 3 && msg[0] == 0x90 && msg[1] == 60 && msg[2] == 100);
    r->messages++;
}
static void
other_receive(void *priv, uint8_t *msg, uint32_t len)
{
    receive(priv, msg, len);
}
static int
receive_sysex(void *priv, uint8_t *msg, uint32_t len, int abort)
{
    receiver_t *r = priv;
    CHECK(!abort && len == 1 && msg && msg[0] == (r->in_sysex ? 0xf7 : 0xf0));
    if (r->in_sysex)
        r->sysex++;
    r->in_sysex = !r->in_sysex;
    return 0;
}
static int
other_sysex(void *priv, uint8_t *msg, uint32_t len, int abort)
{
    return receive_sysex(priv, msg, len, abort);
}
static void
attach(receiver_t *r)
{
    midi_in_handler(1, receive, receive_sysex, room, r);
}
static void
detach(receiver_t *r)
{
    midi_in_handler(0, receive, receive_sysex, room, r);
}
static void
dispatch(void)
{
    uint8_t message[] = { 0x90, 60, 100 }, sysex[] = { 0xf0, 0xf7 };
    midi_in_msg(message, sizeof(message));
    midi_in_sysex(sysex, sizeof(sysex));
    /* A short message takes one poll, SysEx takes one poll per byte. */
    midi_in_poll(NULL);
    for (size_t i = 0; i < sizeof(sysex); i++)
        midi_in_poll(NULL);
}
static void
check_chain(receiver_t **expected, unsigned count)
{
    midi_in_handler_t *node = mih_first, *previous = NULL;
    for (unsigned i = 0; i < count; i++) {
        CHECK(node != NULL);
        if (!node)
            return;
        CHECK((void *) node->priv == expected[i] && node->prev == previous);
        previous = node;
        node     = node->next;
    }
    CHECK(node == NULL && mih_last == previous);
}

/* A card with room for 32 bytes that the guest reads at once. */
static uint8_t  card[128];
static unsigned card_len;
static int
card_room(UNUSED(void *priv))
{
    return 32;
}
static void
card_msg(UNUSED(void *priv), uint8_t *msg, uint32_t len)
{
    CHECK(card_len + len <= sizeof(card));
    memcpy(card + card_len, msg, len);
    card_len += len;
}
static int
card_sysex(void *priv, uint8_t *msg, uint32_t len, int abort)
{
    CHECK(!abort);
    card_msg(priv, msg, len);
    return 0;
}

/* A host port that queues 4096 bytes and sends 3125 bytes per second. */
static uint8_t  wire[SYSEX_SIZE + 3];
static unsigned wire_len;
static double   queued;
static void
port_send(uint8_t *data, unsigned len)
{
    CHECK(len <= 3072 && queued + len <= 4096 && wire_len + len <= sizeof(wire));
    memcpy(wire + wire_len, data, len);
    wire_len += len;
    queued += len;
}
static void
port_note(uint8_t *msg)
{
    port_send(msg, 3);
}

static void
test_long_sysex(void)
{
    uint8_t       first[40] = { 0xf0 }, second[40] = { 0 }, note[] = { 0x90, 60, 100 };
    midi_device_t port = { .play_sysex = port_send, .play_msg = port_note, .pace_sysex = 1, .sysex_part = 3072 };
    midi_t        out  = { .m_out_device = &port };

    /* The second part of a split SysEx has no F0 and does not fit into the card's queue. */
    second[39] = 0xf7;
    midi_in_handler(1, card_msg, card_sysex, card_room, NULL);
    midi_in_sysex(first, sizeof(first));
    midi_in_sysex(second, sizeof(second));
    midi_in_msg(note, sizeof(note));
    for (int i = 0; i < 81; i++)
        midi_in_poll(NULL);
    CHECK(card_len == 83 && card[0] == 0xf0 && card[79] == 0xf7 && !memcmp(card + 80, note, 3));
    midi_in_handlers_clear();

    /* A long SysEx leaves in parts, in order, and never overfills the port. */
    midi_out                 = &out;
    MIDI_evt_len[0x90]       = 3;
    const unsigned int total = SYSEX_SIZE;
    for (unsigned i = 0; i < total; i++)
        midi_raw_out_byte(!i ? 0xf0 : (i == total - 1) ? 0xf7 : (i % 113));
    for (int i = 0; i < 3; i++)
        midi_raw_out_byte(note[i]);
    while (timer_is_enabled(&midi_out_timer)) {
        queued -= (due_us - now_us) / MIDI_BYTE_US;
        if (queued < 0.0)
            queued = 0.0;
        now_us = due_us;
        timer_disable(&midi_out_timer);
        midi_out_timer_poll(NULL);
    }
    CHECK(wire_len == total + 3 && wire[0] == 0xf0 && wire[total - 1] == 0xf7 && !memcmp(wire + total, note, 3));
    for (unsigned i = 1; i < total - 1; i++)
        CHECK(wire[i] == i % 113);
    CHECK(now_us == total * MIDI_BYTE_US); /* The next SysEx waits until this one is out. */
    midi_out = NULL;
}

int
main(void)
{
    receiver_t a = { 0 }, b = { 0 }, c = { 0 }, absent = { 0 };
    attach(&a);
    attach(&b);
    attach(&c);
    check_chain((receiver_t *[]) { &a, &b, &c }, 3);
    dispatch();
    CHECK(a.messages == 1 && b.messages == 1 && c.messages == 1);
    CHECK(a.sysex == 1 && b.sysex == 1 && c.sysex == 1);

    /* Missing or mismatched identities must return without deleting nodes. */
    detach(&absent);
    midi_in_handler(0, other_receive, receive_sysex, room, &b);
    midi_in_handler(0, receive, other_sysex, room, &b);
    midi_in_handler(0, receive, receive_sysex, other_room, &b);
    check_chain((receiver_t *[]) { &a, &b, &c }, 3);

    detach(&b); /* Middle, while preserving both neighbors. */
    check_chain((receiver_t *[]) { &a, &c }, 2);
    dispatch();
    CHECK(a.messages == 2 && b.messages == 1 && c.messages == 2);
    CHECK(a.sysex == 2 && b.sysex == 1 && c.sysex == 2);
    detach(&c); /* Tail, then append again to the surviving list. */
    check_chain((receiver_t *[]) { &a }, 1);
    attach(&b);
    check_chain((receiver_t *[]) { &a, &b }, 2);
    detach(&a); /* Head, while preserving its successor. */
    check_chain((receiver_t *[]) { &b }, 1);
    dispatch();
    CHECK(a.messages == 2 && b.messages == 2 && c.messages == 2);
    CHECK(a.sysex == 2 && b.sysex == 2 && c.sysex == 2);
    detach(&b); /* The only remaining node. */
    check_chain(NULL, 0);
    detach(&b);
    dispatch();
    CHECK(b.messages == 2 && b.sysex == 2);

    /* Preserve removal of all registrations with exactly this identity. */
    attach(&a);
    attach(&a);
    attach(&b);
    detach(&a);
    check_chain((receiver_t *[]) { &b }, 1);
    attach(&c);
    midi_in_handlers_clear();
    check_chain(NULL, 0);
    dispatch();
    CHECK(b.messages == 2 && c.messages == 2);
    test_long_sysex();
    printf("MIDI handlers: %u checks, %u failures\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
