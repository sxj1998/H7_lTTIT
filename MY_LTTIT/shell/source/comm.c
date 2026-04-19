#include "comm.h"

#include "main.h"
#include "ringbuffer.h"

comm_t *comm;

#define UART_RX_BUF_SIZE 128

/* UART RX data is buffered here so the shell can consume it from the main loop. */
static struct rt_ringbuffer uart_rx_rb;
static uint8_t uart_rx_buf[UART_RX_BUF_SIZE];

static inline int uart_rx_available(void)
{
    return (rt_ringbuffer_data_len(&uart_rx_rb) != 0U) ? 1 : 0;
}

static inline int uart_hw_rx_available(void)
{
    return ((USART1->ISR & USART_ISR_RXNE_RXFNE) != 0U) ? 1 : 0;
}

static void uart_tx_wait_ready(void)
{
    while ((USART1->ISR & USART_ISR_TXE_TXFNF) == 0U) {
    }
}

static void uart_tx_putc(char c)
{
    uart_tx_wait_ready();
    USART1->TDR = (uint8_t)c;
}

static void uart_rx_push(char c)
{
    /* Drop newest byte when the software RX queue is full. */
    if (rt_ringbuffer_putchar(&uart_rx_rb, (uint8_t)c) == 0U) {
    }
}

static char uart_rx_pop(void)
{
    char ch;

    (void)rt_ringbuffer_getchar(&uart_rx_rb, (uint8_t *)&ch);
    return ch;
}

static char uart_hw_rx_pop(void)
{
    while (!uart_hw_rx_available()) {
    }

    return (char)(uint8_t)USART1->RDR;
}

static void uart_putc(void *ctx, char c)
{
    (void)ctx;

    uart_tx_putc(c);
}

static char uart_getc(void *ctx)
{
    (void)ctx;

    while (!uart_rx_available() && !uart_hw_rx_available()) {
    }

    if (uart_rx_available()) {
        return uart_rx_pop();
    }

    return uart_hw_rx_pop();
}

static void uart_write(void *ctx, const char *buf, int len)
{
    int index;

    (void)ctx;

    for (index = 0; index < len; index++) {
        uart_tx_putc(buf[index]);
    }
}

static int uart_peek(void *ctx)
{
    (void)ctx;
    return (uart_rx_available() || uart_hw_rx_available()) ? 1 : -1;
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
    rt_ringbuffer_init(&uart_rx_rb, uart_rx_buf, (int32_t)sizeof(uart_rx_buf));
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
        char ch;

        ch = (char)(uint8_t)USART1->RDR;
        uart_rx_push(ch);
    }
}
