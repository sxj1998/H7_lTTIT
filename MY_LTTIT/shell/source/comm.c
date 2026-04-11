#include "comm.h"

#include "main.h"

comm_t *comm;

#define UART_RX_BUF_SIZE 128

static volatile uint16_t uart_rx_head;
static volatile uint16_t uart_rx_tail;
static volatile char uart_rx_buf[UART_RX_BUF_SIZE];

static uint16_t uart_rx_next(uint16_t index)
{
    return (uint16_t)((index + 1U) % UART_RX_BUF_SIZE);
}

static void uart_putc(void *ctx, char c)
{
    (void)ctx;

    while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0U) {
    }
    USART1->TDR = (uint8_t)c;
}

static char uart_getc(void *ctx)
{
    uint16_t tail;
    char ch;

    (void)ctx;

    while (uart_rx_head == uart_rx_tail) {
    }

    tail = uart_rx_tail;
    ch = uart_rx_buf[tail];
    uart_rx_tail = uart_rx_next(tail);
    return ch;
}

static void uart_write(void *ctx, const char *buf, int len)
{
    int index;

    (void)ctx;

    for (index = 0; index < len; index++) {
        uart_putc(NULL, buf[index]);
    }
}

static int uart_peek(void *ctx)
{
    (void)ctx;
    return (uart_rx_head != uart_rx_tail) ? 1 : -1;
}

static comm_t uart_comm = {
    .putc = uart_putc,
    .getc = uart_getc,
    .write = uart_write,
    .peek = uart_peek,
    .ctx = NULL,
};

void comm_init_uart(void *ctx)
{
    uart_rx_head = 0U;
    uart_rx_tail = 0U;
    uart_comm.ctx = ctx;
    comm = &uart_comm;
}

void comm_uart_irq_handler(void)
{
    uint32_t isr;

    isr = USART1->ISR;
    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }

    while ((USART1->ISR & USART_ISR_RXNE_RXFNE) != 0U) {
        uint16_t head;
        uint16_t next;
        char ch;

        ch = (char)(uint8_t)USART1->RDR;
        head = uart_rx_head;
        next = uart_rx_next(head);
        if (next != uart_rx_tail) {
            uart_rx_buf[head] = ch;
            uart_rx_head = next;
        }
    }
}
