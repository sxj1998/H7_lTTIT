#include "shell.h"

#include "comm.h"
#include "heap.h"
#include "lttit_demo.h"

#include <stdio.h>
#include <string.h>

static char linebuf[SHELL_MAX_LINE];
static char *argv_buf[SHELL_MAX_ARGS];
static int line_pos;
static int prompt_shown;

static int cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    comm_write("commands: help mem demo\r\n", 25);
    return 0;
}

static int cmd_mem(int argc, char **argv)
{
    char buf[128];
    struct heap_stats st;
    int len;

    (void)argc;
    (void)argv;

    st = heap_get_stats();
    len = snprintf(buf, sizeof(buf),
                   "heap_remain=%u free_iter=%u max_block=%u free_blocks=%u\r\n",
                   (unsigned)st.remain_size,
                   (unsigned)st.free_size_iter,
                   (unsigned)st.max_free_block,
                   (unsigned)st.free_blocks);
    if (len > 0) {
        comm_write(buf, len);
    }
    return 0;
}

static int cmd_demo(int argc, char **argv)
{
    char buf[256];
    LTTIT_DemoResult result;
    int len;

    (void)argc;
    (void)argv;

    memset(&result, 0, sizeof(result));
    LTTIT_Demo_Run(&result);

    len = snprintf(buf, sizeof(buf),
                   "demo result=%s lib=%s mg=%s qp=%u sp=%u hp=%u pp=%u rb=%u rx=%u pt=%u mp=%u\r\n",
                   (result.passed != 0U) ? "PASS" : "FAIL",
                   ((result.queue_passed != 0U) &&
                    (result.stack_passed != 0U) &&
                    (result.hashmap_passed != 0U) &&
                    (result.prefix_passed != 0U) &&
                    (result.rbtree_passed != 0U) &&
                    (result.radix_passed != 0U) &&
                    (result.pttree_passed != 0U)) ? "PASS" : "FAIL",
                   (result.mg_passed != 0U) ? "PASS" : "FAIL",
                   (unsigned)result.queue_passed,
                   (unsigned)result.stack_passed,
                   (unsigned)result.hashmap_passed,
                   (unsigned)result.prefix_passed,
                   (unsigned)result.rbtree_passed,
                   (unsigned)result.radix_passed,
                   (unsigned)result.pttree_passed,
                   (unsigned)result.mg_passed);
    if (len > 0) {
        comm_write(buf, len);
    }

    len = snprintf(buf, sizeof(buf),
                   "demo values: queue=%u stack=%u prefix=%u rbtree=%u radix=%u pttree=%u\r\n",
                   (unsigned)result.queue_sum,
                   (unsigned)result.stack_sum,
                   (unsigned)result.prefix_hits,
                   (unsigned)result.rbtree_sum,
                   (unsigned)result.radix_value,
                   (unsigned)result.pttree_value);
    if (len > 0) {
        comm_write(buf, len);
    }
    return 0;
}

struct cmd_entry {
    const char *name;
    int (*func)(int argc, char **argv);
};

static const struct cmd_entry cmd_table[] = {
    {"help", cmd_help},
    {"mem", cmd_mem},
    {"demo", cmd_demo},
    {NULL, NULL}
};

void shell_init(void)
{
    line_pos = 0;
    prompt_shown = 0;
    memset(linebuf, 0, sizeof(linebuf));
}

int shell_readline(char *buf, int max)
{
    int pos;

    pos = 0;
    for (;;) {
        char c;

        c = comm_getc();
        if ((c == '\r') || (c == '\n')) {
            comm_write("\r\n", 2);
            buf[pos] = '\0';
            return pos;
        }

        if ((c == '\b') || (c == 127)) {
            if (pos > 0) {
                pos--;
                comm_write(SHELL_BACKSPACE_SEQ, SHELL_BACKSPACE_SEQ_LEN);
            }
            continue;
        }

        if (pos < (max - 1)) {
            buf[pos++] = c;
            comm_putc(c);
        }
    }
}

int shell_parse(char *line, char **argv, int max)
{
    int argc;

    argc = 0;
    while ((*line != '\0') && (argc < max)) {
        while (*line == ' ') {
            line++;
        }
        if (*line == '\0') {
            break;
        }

        argv[argc++] = line;
        while ((*line != '\0') && (*line != ' ')) {
            line++;
        }
        if (*line != '\0') {
            *line++ = '\0';
        }
    }

    return argc;
}

void shell_exec(int argc, char **argv)
{
    int index;

    for (index = 0; cmd_table[index].name != NULL; index++) {
        if (strcmp(argv[0], cmd_table[index].name) == 0) {
            cmd_table[index].func(argc, argv);
            return;
        }
    }

    comm_write("unknown command\r\n", 17);
}

void shell_main(void)
{
    int len;
    int argc;

    comm_write(SHELL_PROMPT, (int)strlen(SHELL_PROMPT));
    len = shell_readline(linebuf, SHELL_MAX_LINE);
    if (len <= 0) {
        return;
    }

    argc = shell_parse(linebuf, argv_buf, SHELL_MAX_ARGS);
    if (argc > 0) {
        shell_exec(argc, argv_buf);
    }
}

void shell_on_message(const char *msg, int len)
{
    int argc;

    if ((msg == NULL) || (len <= 0)) {
        return;
    }

    if (len >= SHELL_MAX_LINE) {
        len = SHELL_MAX_LINE - 1;
    }

    memcpy(linebuf, msg, (size_t)len);
    linebuf[len] = '\0';

    argc = shell_parse(linebuf, argv_buf, SHELL_MAX_ARGS);
    if (argc > 0) {
        shell_exec(argc, argv_buf);
    }
}

void shell_poll(void)
{
    char c;
    int argc;

    if (prompt_shown == 0) {
        comm_write(SHELL_PROMPT, 2);
        prompt_shown = 1;
    }

    if (comm_peek() < 0) {
        return;
    }

    c = comm_getc();
    if ((c == '\r') || (c == '\n')) {
        comm_write("\r\n", 2);
        linebuf[line_pos] = '\0';
        argc = shell_parse(linebuf, argv_buf, SHELL_MAX_ARGS);
        if (argc > 0) {
            shell_exec(argc, argv_buf);
        }
        line_pos = 0;
        linebuf[0] = '\0';
        comm_write(SHELL_PROMPT, 2);
        return;
    }

    if ((c == '\b') || (c == 127)) {
        if (line_pos > 0) {
            line_pos--;
            linebuf[line_pos] = '\0';
            comm_write(SHELL_BACKSPACE_SEQ, SHELL_BACKSPACE_SEQ_LEN);
        }
        return;
    }

    if (line_pos < (SHELL_MAX_LINE - 1)) {
        linebuf[line_pos++] = c;
        linebuf[line_pos] = '\0';
        comm_putc(c);
    }
}
