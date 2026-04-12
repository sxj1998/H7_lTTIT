#include "shell.h"

#include "comm.h"
#include "fs.h"
#include "heap.h"
#include "lttit_demo.h"
#include "vfs.h"

#include <stdio.h>
#include <string.h>

static char linebuf[SHELL_MAX_LINE];
static char *argv_buf[SHELL_MAX_ARGS];
static char cwd[64];
static char shell_path[64];
static int line_pos;
static int prompt_shown;

static int shell_is_delim(char c)
{
    return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n');
}

static void make_abs_path(char *out, const char *in)
{
    if ((in == NULL) || (in[0] == '\0')) {
        strcpy(out, cwd[0] != '\0' ? cwd : "/");
        return;
    }

    if (in[0] == '/') {
        strncpy(out, in, 63);
        out[63] = '\0';
        return;
    }

    if ((cwd[0] == '\0') || (strcmp(cwd, "/") == 0)) {
        snprintf(out, 64, "/%s", in);
    } else {
        snprintf(out, 64, "%s/%s", cwd, in);
    }
}

static int cmd_help(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    comm_write("commands: help mem demo ls cat touch mkdir cd vfs\r\n", 51);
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
    const LTTIT_DemoResult *result;
    int len;

    (void)argc;
    (void)argv;

    result = LTTIT_Demo_GetLastResult();
    if (result == NULL) {
        comm_write("demo unavailable\r\n", 18);
        return -1;
    }

    len = snprintf(buf, sizeof(buf),
                   "demo result=%s lib=%s mg=%s fs=%s vfs=%s qp=%u sp=%u hp=%u pp=%u rb=%u rx=%u pt=%u mp=%u fe=%u ve=%u\r\n",
                   (result->passed != 0U) ? "PASS" : "FAIL",
                   ((result->queue_passed != 0U) &&
                    (result->stack_passed != 0U) &&
                    (result->hashmap_passed != 0U) &&
                    (result->prefix_passed != 0U) &&
                    (result->rbtree_passed != 0U) &&
                    (result->radix_passed != 0U) &&
                    (result->pttree_passed != 0U)) ? "PASS" : "FAIL",
                   (result->mg_passed != 0U) ? "PASS" : "FAIL",
                   (result->fs_passed != 0U) ? "PASS" : "FAIL",
                   (result->vfs_passed != 0U) ? "PASS" : "FAIL",
                   (unsigned)result->queue_passed,
                   (unsigned)result->stack_passed,
                   (unsigned)result->hashmap_passed,
                   (unsigned)result->prefix_passed,
                   (unsigned)result->rbtree_passed,
                   (unsigned)result->radix_passed,
                   (unsigned)result->pttree_passed,
                   (unsigned)result->mg_passed,
                   (unsigned)result->fs_entries,
                   (unsigned)result->vfs_entries);
    if (len > 0) {
        comm_write(buf, len);
    }

    len = snprintf(buf, sizeof(buf),
                   "demo values: queue=%u stack=%u prefix=%u rbtree=%u radix=%u pttree=%u\r\n",
                   (unsigned)result->queue_sum,
                   (unsigned)result->stack_sum,
                   (unsigned)result->prefix_hits,
                   (unsigned)result->rbtree_sum,
                   (unsigned)result->radix_value,
                   (unsigned)result->pttree_value);
    if (len > 0) {
        comm_write(buf, len);
    }
    return 0;
}

static int cmd_ls(int argc, char **argv)
{
    struct dirent entries[8];
    int nread;
    int i;

    make_abs_path(shell_path, (argc > 1) ? argv[1] : cwd);
    if (fs_readdir(shell_path, entries, 8, &nread) != 0) {
        comm_write("ls failed\r\n", 11);
        return -1;
    }

    for (i = 0; i < nread; i++) {
        comm_write(entries[i].name, (int)strlen(entries[i].name));
        comm_write("\r\n", 2);
    }
    return 0;
}

static int cmd_touch(int argc, char **argv)
{
    struct inode *ino;

    if (argc < 2) {
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    if (fs_open(shell_path, O_CREAT | O_RDWR, &ino) != 0) {
        comm_write("touch failed\r\n", 14);
        return -1;
    }
    fs_close(ino);
    return 0;
}

static int cmd_cat(int argc, char **argv)
{
    struct inode *ino;
    char buf[64];
    int len;

    if (argc < 2) {
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    if (fs_open(shell_path, O_RDONLY, &ino) != 0) {
        comm_write("cat failed\r\n", 12);
        return -1;
    }

    len = fs_read(ino, 0U, buf, sizeof(buf) - 1);
    fs_close(ino);
    if (len < 0) {
        comm_write("cat read failed\r\n", 17);
        return -1;
    }

    buf[len] = '\0';
    comm_write(buf, len);
    comm_write("\r\n", 2);
    return 0;
}

static int cmd_mkdir(int argc, char **argv)
{
    struct inode *ino;

    if (argc < 2) {
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    if (fs_mkdir(shell_path, &ino) != 0) {
        comm_write("mkdir failed\r\n", 14);
        return -1;
    }
    fs_close(ino);
    return 0;
}

static int cmd_cd(int argc, char **argv)
{
    struct dirent entries[1];
    int nread;

    if (argc < 2) {
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    if (fs_readdir(shell_path, entries, 1, &nread) != 0) {
        comm_write("cd failed\r\n", 11);
        return -1;
    }

    strncpy(cwd, shell_path, sizeof(cwd) - 1);
    cwd[sizeof(cwd) - 1] = '\0';
    return 0;
}

static int cmd_vfs(int argc, char **argv)
{
    char buf[160];
    struct vfs_dump_ctx ctx;
    int len;

    (void)argc;
    (void)argv;

    memset(buf, 0, sizeof(buf));
    ctx.buf = buf;
    ctx.len = (int)sizeof(buf);
    ctx.pos = 0;

    len = vfs_dump(&ctx);
    if (len <= 0) {
        comm_write("vfs empty\r\n", 11);
        return 0;
    }

    comm_write(buf, len);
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
    {"ls", cmd_ls},
    {"cat", cmd_cat},
    {"touch", cmd_touch},
    {"mkdir", cmd_mkdir},
    {"cd", cmd_cd},
    {"vfs", cmd_vfs},
    {NULL, NULL}
};

void shell_init(void)
{
    line_pos = 0;
    prompt_shown = 0;
    strcpy(cwd, "/");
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
        while (shell_is_delim(*line)) {
            line++;
        }
        if (*line == '\0') {
            break;
        }

        argv[argc++] = line;
        while ((*line != '\0') && !shell_is_delim(*line)) {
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

    if ((argc <= 0) || (argv == NULL) || (argv[0] == NULL) || (argv[0][0] == '\0')) {
        return;
    }

    for (index = 0; cmd_table[index].name != NULL; index++) {
        if (strcmp(argv[0], cmd_table[index].name) == 0) {
            cmd_table[index].func(argc, argv);
            return;
        }
    }

    comm_write("unknown command: ", 17);
    comm_write(argv[0], (int)strlen(argv[0]));
    comm_write("\r\n", 2);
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
