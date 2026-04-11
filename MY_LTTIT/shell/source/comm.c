#include "comm.h"

#include "main.h"

comm_t *comm;

static void uart_putc(void *ctx, char c)
{
    (void)ctx;

    while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0U) {
    }
    USART1->TDR = (uint8_t)c;
}

static char uart_getc(void *ctx)
{
    (void)ctx;

    while ((USART1->ISR & USART_ISR_RXNE_RXFNE) == 0U) {
    }
    return (char)(uint8_t)USART1->RDR;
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
    return ((USART1->ISR & USART_ISR_RXNE_RXFNE) != 0U) ? 1 : -1;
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
    uart_comm.ctx = ctx;
    comm = &uart_comm;
}
