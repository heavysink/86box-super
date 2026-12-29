/* The real AudioPCI code gives each byte of a SysEx to the guest once. */
#include "../../src/sound/snd_audiopci.c"

void
pci_irq(UNUSED(uint8_t slot), UNUSED(uint8_t pci_int), UNUSED(int level), UNUSED(int set), UNUSED(uint8_t *irq_state))
{
}

int
main(void)
{
    static es137x_t dev;
    uint8_t         sent[20];
    uint8_t         got[sizeof(sent)];
    unsigned        sent_len = 0;
    unsigned        got_len  = 0;

    for (unsigned i = 0; i < sizeof(sent); i++)
        sent[i] = i;
    sent[0]                = 0xf0;
    sent[sizeof(sent) - 1] = 0xf7;

    /* Like midi.c: one byte at a time, and again when the card had no room.
       The guest is slower than the sender, so the card's queue gets full. */
    for (unsigned i = 0; i < 100; i++) {
        if ((sent_len < sizeof(sent)) && !es137x_input_sysex(&dev, sent + sent_len, 1, 0))
            sent_len++;
        if ((i % 3) == 0)
            es137x_scan_fifo(&dev);
        if ((dev.uart_status & UART_STATUS_RXRDY) && (got_len < sizeof(got))) {
            got[got_len++] = dev.uart_data;
            es137x_set_rx_irq(&dev, 0);
        }
    }

    if ((sent_len != sizeof(sent)) || (got_len != sizeof(got)) || memcmp(got, sent, sizeof(sent))) {
        fprintf(stderr, "FAIL: %u of %zu bytes sent, the guest got %u\n", sent_len, sizeof(sent), got_len);
        return 1;
    }

    puts("PASS: AudioPCI SysEx input");
    return 0;
}
