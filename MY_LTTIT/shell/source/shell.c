#include "shell.h"

#include "bpf_builder.h"
#include "comm.h"
#include "csc_bpf_demo.h"
#include "ccbpf.h"
#include "fs.h"
#include "heap.h"
#include "lttit_demo.h"
#include "ir.h"
#include "ir_lowering.h"
#include "lexer.h"
#include "parser.h"
#include "rtos_stress.h"
#include "tcpip_demo.h"
#include "vfs.h"
#include "vim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern volatile uint32_t g_screen_tick_debug;
extern volatile uint32_t g_screen_page_debug;

static char linebuf[SHELL_MAX_LINE];
static char *argv_buf[SHELL_MAX_ARGS];
static char cwd[64];
static char shell_path[64];
static int line_pos;
static int prompt_shown;

static const char g_default_sched_src[] =
    "struct led_ctx {\n"
    "    unsigned int tick;\n"
    "    unsigned int led_on;\n"
    "};\n"
    "\n"
    "int hook(void *ctx)\n"
    "{\n"
    "    unsigned int x;\n"
    "    unsigned int y;\n"
    "    struct led_ctx *lc;\n"
    "\n"
    "    lc = (struct led_ctx *)&ctx[0];\n"
    "    x = lc->tick;\n"
    "    y = lc->led_on;\n"
    "    return x + y;\n"
    "}\n";

static void shell_write_text(const char *buf, int len)
{
    int i;

    if ((buf == NULL) || (len <= 0)) {
        return;
    }

    for (i = 0; i < len; i++) {
        if (buf[i] == '\n') {
            comm_write("\r\n", 2);
        } else {
            comm_putc(buf[i]);
        }
    }
}

static int shell_load_text_file(const char *path, char **buf_out, size_t *len_out)
{
    struct inode *ino;
    uint32_t file_len;
    char *buf;
    int read_len;

    if ((path == NULL) || (buf_out == NULL) || (len_out == NULL)) {
        return -1;
    }

    *buf_out = NULL;
    *len_out = 0U;

    if (fs_open(path, O_RDONLY, &ino) != 0) {
        return -1;
    }

    file_len = fs_get_size(ino);
    buf = (char *)heap_malloc((size_t)file_len + 1U);
    if (buf == NULL) {
        fs_close(ino);
        return -1;
    }

    read_len = fs_read(ino, 0U, buf, file_len);
    fs_close(ino);
    if (read_len != (int)file_len) {
        heap_free(buf);
        return -1;
    }

    buf[file_len] = '\0';
    *buf_out = buf;
    *len_out = (size_t)file_len;
    return 0;
}

static int shell_read_exact(void *buf, size_t len)
{
    uint8_t *out;
    size_t i;

    if ((buf == NULL) && (len != 0U)) {
        return -1;
    }

    out = (uint8_t *)buf;
    for (i = 0U; i < len; i++) {
        out[i] = (uint8_t)comm_getc();
    }
    return 0;
}

static int shell_compile_ccbpf(const char *src, size_t src_len,
                               uint8_t **image_out, size_t *image_len_out)
{
    struct lexer lex;
    struct Parser *parser;
    struct ir_mes im;
    struct bpf_builder builder;
    uint8_t *image;
    uint8_t *heap_image;
    int prog_len;
    size_t packed_len;

    if ((src == NULL) || (image_out == NULL) || (image_len_out == NULL)) {
        return -1;
    }

    *image_out = NULL;
    *image_len_out = 0U;

    compiler_init(16U, (4U * 1024U), (2U * 1024U));
    ir_init();
    lexer_set_input_buffer(src, src_len);
    lexer_init(&lex);

    parser = parser_new(&lex);
    if (parser == NULL) {
        frontend_destroy(&lex);
        return -1;
    }

    parser_program(parser);
    ir_mes_get(&im);

    bpf_builder_init(&builder, (3U * 1024U));
    ir_lower_program(im.ir_head, im.label_count, &builder);

    prog_len = bpf_builder_count(&builder);
    image = ccbpf_pack_memory(bpf_builder_data(&builder), (size_t)prog_len, &packed_len);
    if (image == NULL) {
        bpf_builder_free(&builder);
        frontend_destroy(&lex);
        return -1;
    }

    heap_image = (uint8_t *)heap_malloc(packed_len);
    if (heap_image == NULL) {
        bpf_builder_free(&builder);
        frontend_destroy(&lex);
        return -1;
    }

    memcpy(heap_image, image, packed_len);
    *image_out = heap_image;
    *image_len_out = packed_len;
    frontend_destroy(&lex);
    bpf_builder_free(&builder);
    return 0;
}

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

    comm_write("commands: help mem demo ls cat touch mkdir cd vfs vim stress tcpip csc ccbpf screen bpf_hook bpf_unhook bpf_put\r\n",
               (int)(sizeof("commands: help mem demo ls cat touch mkdir cd vfs vim stress tcpip csc ccbpf screen bpf_hook bpf_unhook bpf_put\r\n") - 1U));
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
    shell_write_text(buf, len);
    if ((len == 0) || (buf[len - 1] != '\n')) {
        comm_write("\r\n", 2);
    }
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

static int cmd_vim(int argc, char **argv)
{
    if (argc < 2) {
        comm_write("usage: vim <path>\r\n", 19);
        return -1;
    }

    make_abs_path(shell_path, argv[1]);
    vim_main(shell_path);
    return 0;
}

static int cmd_stress(int argc, char **argv)
{
    char buf[256];
    struct rtos_stress_snapshot snap;
    int len;

    if (argc < 2) {
        comm_write("usage: stress <start|stop|stat|reset>\r\n", 40);
        return -1;
    }

    if (strcmp(argv[1], "start") == 0) {
        rtos_stress_start();
        comm_write("stress started\r\n", 16);
        return 0;
    }

    if (strcmp(argv[1], "stop") == 0) {
        rtos_stress_stop();
        comm_write("stress stopped\r\n", 16);
        return 0;
    }

    if (strcmp(argv[1], "reset") == 0) {
        rtos_stress_reset();
        comm_write("stress reset\r\n", 14);
        return 0;
    }

    if (strcmp(argv[1], "stat") == 0) {
        rtos_stress_get_snapshot(&snap);
        len = snprintf(buf, sizeof(buf),
                       "stress init=%u enabled=%u workers=%u starts=%lu stops=%lu rounds=%lu errors=%lu total=%lu\r\n",
                       (unsigned)snap.initialized,
                       (unsigned)snap.enabled,
                       (unsigned)snap.worker_count,
                       (unsigned long)snap.start_count,
                       (unsigned long)snap.stop_count,
                       (unsigned long)snap.supervisor_rounds,
                       (unsigned long)snap.error_count,
                       (unsigned long)snap.total_iterations);
        if (len > 0) {
            comm_write(buf, len);
        }

        len = snprintf(buf, sizeof(buf),
                       "stress worker0=%lu worker1=%lu worker2=%lu worker3=%lu\r\n",
                       (unsigned long)snap.worker_iterations[0],
                       (unsigned long)snap.worker_iterations[1],
                       (unsigned long)snap.worker_iterations[2],
                       (unsigned long)snap.worker_iterations[3]);
        if (len > 0) {
            comm_write(buf, len);
        }
        return 0;
    }

    comm_write("stress unknown subcommand\r\n", 27);
    return -1;
}

static int cmd_tcpip(int argc, char **argv)
{
    char buf[192];
    struct tcpip_demo_snapshot snap;
    uint32_t loops;
    uint32_t payload_len;
    int rc;
    int len;

    if (argc < 2) {
        comm_write("usage: tcpip <stat|test|stress> [loops] [len]\r\n", 48);
        return -1;
    }

    rc = tcpip_demo_init();
    if (rc != 0) {
        len = snprintf(buf, sizeof(buf), "tcpip init failed rc=%d\r\n", rc);
        if (len > 0) {
            comm_write(buf, len);
        }
        return rc;
    }

    if (strcmp(argv[1], "stat") == 0) {
        tcpip_demo_get_snapshot(&snap);
        len = snprintf(buf, sizeof(buf),
                       "tcpip init=%u ready=%u loops=%lu pass=%lu fail=%lu last_err=%lu last_len=%lu\r\n",
                       (unsigned)snap.initialized,
                       (unsigned)snap.server_ready,
                       (unsigned long)snap.loop_count,
                       (unsigned long)snap.pass_count,
                       (unsigned long)snap.fail_count,
                       (unsigned long)snap.last_error,
                       (unsigned long)snap.last_payload_len);
        if (len > 0) {
            comm_write(buf, len);
        }
        return 0;
    }

    loops = (argc > 2) ? (uint32_t)strtoul(argv[2], NULL, 0) : 1U;
    payload_len = (argc > 3) ? (uint32_t)strtoul(argv[3], NULL, 0) : 24U;

    if ((strcmp(argv[1], "test") != 0) && (strcmp(argv[1], "stress") != 0)) {
        comm_write("tcpip unknown subcommand\r\n", 26);
        return -1;
    }

    rc = tcpip_demo_self_test(loops, payload_len);
    len = snprintf(buf, sizeof(buf),
                   "tcpip %s rc=%d loops=%lu len=%lu\r\n",
                   argv[1],
                   rc,
                   (unsigned long)loops,
                   (unsigned long)payload_len);
    if (len > 0) {
        comm_write(buf, len);
    }
    return rc;
}

static int cmd_csc(int argc, char **argv)
{
    char buf[192];
    struct csc_demo_snapshot snap;
    uint32_t loops;
    uint32_t payload_len;
    int rc;
    int len;

    if (argc < 2) {
        comm_write("usage: csc <stat|test> [loops] [len]\r\n",
                   (int)(sizeof("usage: csc <stat|test> [loops] [len]\r\n") - 1U));
        return -1;
    }

    rc = csc_demo_init();
    if (rc != 0) {
        len = snprintf(buf, sizeof(buf), "csc init failed rc=%d\r\n", rc);
        if (len > 0) {
            comm_write(buf, len);
        }
        return rc;
    }

    if (strcmp(argv[1], "stat") == 0) {
        csc_demo_get_snapshot(&snap);
        len = snprintf(buf, sizeof(buf),
                       "csc init=%u loops=%lu pass=%lu fail=%lu ccnet=%lu scp_tx=%lu scp_rx=%lu rpc=%lu last_err=%lu last_len=%lu\r\n",
                       (unsigned)snap.initialized,
                       (unsigned long)snap.loop_count,
                       (unsigned long)snap.pass_count,
                       (unsigned long)snap.fail_count,
                       (unsigned long)snap.ccnet_packets,
                       (unsigned long)snap.scp_tx_packets,
                       (unsigned long)snap.scp_rx_packets,
                       (unsigned long)snap.rpc_calls,
                       (unsigned long)snap.last_error,
                       (unsigned long)snap.last_payload_len);
        if (len > 0) {
            comm_write(buf, len);
        }
        return 0;
    }

    if (strcmp(argv[1], "test") != 0) {
        comm_write("csc unknown subcommand\r\n",
                   (int)(sizeof("csc unknown subcommand\r\n") - 1U));
        return -1;
    }

    loops = (argc > 2) ? (uint32_t)strtoul(argv[2], NULL, 0) : 1U;
    payload_len = (argc > 3) ? (uint32_t)strtoul(argv[3], NULL, 0) : 24U;
    rc = csc_demo_self_test(loops, payload_len);
    len = snprintf(buf, sizeof(buf),
                   "csc test rc=%d loops=%lu len=%lu\r\n",
                   rc,
                   (unsigned long)loops,
                   (unsigned long)payload_len);
    if (len > 0) {
        comm_write(buf, len);
    }
    return rc;
}

static int cmd_ccbpf(int argc, char **argv)
{
    char buf[160];
    struct ccbpf_demo_snapshot snap;
    int rc;
    int len;

    if (argc < 2) {
        comm_write("usage: ccbpf <stat|test>\r\n",
                   (int)(sizeof("usage: ccbpf <stat|test>\r\n") - 1U));
        return -1;
    }

    if (strcmp(argv[1], "stat") == 0) {
        ccbpf_demo_get_snapshot(&snap);
        len = snprintf(buf, sizeof(buf),
                       "ccbpf init=%u attached=%u pass=%lu fail=%lu last_err=%lu last_result=%lu image=%lu\r\n",
                       (unsigned)snap.initialized,
                       (unsigned)snap.attached,
                       (unsigned long)snap.pass_count,
                       (unsigned long)snap.fail_count,
                       (unsigned long)snap.last_error,
                       (unsigned long)snap.last_result,
                       (unsigned long)snap.last_image_len);
        if (len > 0) {
            comm_write(buf, len);
        }
        return 0;
    }

    if (strcmp(argv[1], "test") != 0) {
        comm_write("ccbpf unknown subcommand\r\n",
                   (int)(sizeof("ccbpf unknown subcommand\r\n") - 1U));
        return -1;
    }

    rc = ccbpf_demo_self_test();
    len = snprintf(buf, sizeof(buf), "ccbpf test rc=%d\r\n", rc);
    if (len > 0) {
        comm_write(buf, len);
    }
    return rc;
}

static int cmd_screen(int argc, char **argv)
{
    char buf[128];
    const char *text;
    int len;

    (void)argc;
    (void)argv;

    text = ((g_screen_page_debug & 1U) != 0U) ? "TEST" : "HELLO WORLD";
    len = snprintf(buf, sizeof(buf),
                   "screen tick=%lu page=%lu text=%s\r\n",
                   (unsigned long)g_screen_tick_debug,
                   (unsigned long)g_screen_page_debug,
                   text);
    if (len > 0) {
        comm_write(buf, len);
    }
    return 0;
}

static int cmd_bpf_hook(int argc, char **argv)
{
    const char *hook_name;
    const char *path;
    const char *src;
    char *src_buf;
    uint8_t *image;
    size_t src_len;
    size_t image_len;
    int rc;
    int len;
    char buf[192];

    if ((argc < 2) || (argc > 3)) {
        comm_write("usage: bpf_hook <hook_name> [src_path]\r\n",
                   (int)(sizeof("usage: bpf_hook <hook_name> [src_path]\r\n") - 1U));
        return -1;
    }

    hook_name = argv[1];
    path = (argc > 2) ? argv[2] : NULL;
    src = g_default_sched_src;
    src_buf = NULL;
    src_len = sizeof(g_default_sched_src) - 1U;

    if (path != NULL) {
        rc = shell_load_text_file(path, &src_buf, &src_len);
        if (rc != 0) {
            len = snprintf(buf, sizeof(buf), "bpf_hook load source failed: %s\r\n", path);
            if (len > 0) {
                comm_write(buf, len);
            }
            return rc;
        }
        src = src_buf;
    }

    rc = shell_compile_ccbpf(src, src_len, &image, &image_len);
    if (src_buf != NULL) {
        heap_free(src_buf);
    }
    if (rc != 0) {
        comm_write("bpf_hook compile failed\r\n", 26);
        return rc;
    }

    hook_detach(hook_name);
    rc = hook_attach(hook_name, image, image_len);
    heap_free(image);
    if (rc != 0) {
        len = snprintf(buf, sizeof(buf), "bpf_hook attach failed: %s\r\n", hook_name);
        if (len > 0) {
            comm_write(buf, len);
        }
        return rc;
    }

    len = snprintf(buf, sizeof(buf),
                   "bpf_hook ok hook=%s src=%s image=%lu\r\n",
                   hook_name,
                   (path != NULL) ? path : "<builtin>",
                   (unsigned long)image_len);
    if (len > 0) {
        comm_write(buf, len);
    }
    return 0;
}

static int cmd_bpf_unhook(int argc, char **argv)
{
    char buf[128];
    int len;
    int rc;

    if (argc != 2) {
        comm_write("usage: bpf_unhook <hook_name>\r\n",
                   (int)(sizeof("usage: bpf_unhook <hook_name>\r\n") - 1U));
        return -1;
    }

    rc = hook_detach(argv[1]);
    len = snprintf(buf, sizeof(buf), "bpf_unhook rc=%d hook=%s\r\n", rc, argv[1]);
    if (len > 0) {
        comm_write(buf, len);
    }
    return rc;
}

static int cmd_bpf_put(int argc, char **argv)
{
    const char *path;
    struct inode *ino;
    uint8_t *buf;
    size_t len;
    uint32_t size;
    int rc;
    int written;
    char line[128];

    if (argc != 3) {
        comm_write("usage: bpf_put <remote_path> <size>\r\n",
                   (int)(sizeof("usage: bpf_put <remote_path> <size>\r\n") - 1U));
        return -1;
    }

    path = argv[1];
    size = (uint32_t)strtoul(argv[2], NULL, 0);
    if (size == 0U) {
        comm_write("bpf_put invalid size\r\n", 22);
        return -1;
    }

    buf = (uint8_t *)heap_malloc((size_t)size);
    if (buf == NULL) {
        comm_write("bpf_put alloc failed\r\n", 22);
        return -1;
    }

    comm_write("send raw payload now\r\n", 22);
    rc = shell_read_exact(buf, (size_t)size);
    if (rc != 0) {
        heap_free(buf);
        comm_write("bpf_put read failed\r\n", 21);
        return rc;
    }

    if (fs_open(path, O_CREAT | O_RDWR, &ino) != 0) {
        heap_free(buf);
        comm_write("bpf_put open failed\r\n", 21);
        return -1;
    }

    written = fs_write(ino, 0U, buf, size);
    fs_close(ino);
    heap_free(buf);
    if (written != (int)size) {
        comm_write("bpf_put write failed\r\n", 22);
        return -1;
    }

    len = snprintf(line, sizeof(line), "bpf_put ok path=%s size=%lu\r\n",
                   path, (unsigned long)size);
    if (len > 0) {
        comm_write(line, (int)len);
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
    {"ls", cmd_ls},
    {"cat", cmd_cat},
    {"touch", cmd_touch},
    {"mkdir", cmd_mkdir},
    {"cd", cmd_cd},
    {"vfs", cmd_vfs},
    {"vim", cmd_vim},
    {"stress", cmd_stress},
    {"tcpip", cmd_tcpip},
    {"csc", cmd_csc},
    {"ccbpf", cmd_ccbpf},
    {"screen", cmd_screen},
    {"bpf_hook", cmd_bpf_hook},
    {"bpf_unhook", cmd_bpf_unhook},
    {"bpf_put", cmd_bpf_put},
    {NULL, NULL}
};

static int shell_common_prefix_len(const char *a, const char *b)
{
    int len;

    len = 0;
    while ((a[len] != '\0') && (b[len] != '\0') && (a[len] == b[len])) {
        len++;
    }
    return len;
}

static void shell_redraw_line(void)
{
    comm_write("\r", 1);
    comm_write("\x1b[2K", 4);
    comm_write(SHELL_PROMPT, (int)strlen(SHELL_PROMPT));
    if (line_pos > 0) {
        comm_write(linebuf, line_pos);
    }
}

static void shell_set_line(const char *text)
{
    size_t len;

    if (text == NULL) {
        line_pos = 0;
        linebuf[0] = '\0';
        shell_redraw_line();
        return;
    }

    len = strlen(text);
    if (len >= sizeof(linebuf)) {
        len = sizeof(linebuf) - 1U;
    }

    memcpy(linebuf, text, len);
    linebuf[len] = '\0';
    line_pos = (int)len;
    shell_redraw_line();
}

static void shell_list_candidates(const char *const *items, int count)
{
    int i;

    if ((items == NULL) || (count <= 0)) {
        return;
    }

    comm_write("\r\n", 2);
    for (i = 0; i < count; i++) {
        comm_write(items[i], (int)strlen(items[i]));
        comm_write("\r\n", 2);
    }
    shell_redraw_line();
}

static int shell_complete_command(void)
{
    const char *matches[16];
    const char *first;
    int prefix_len;
    int match_count;
    int i;
    int input_len;
    char completed[SHELL_MAX_LINE];

    input_len = line_pos;
    match_count = 0;
    first = NULL;
    prefix_len = 0;

    for (i = 0; cmd_table[i].name != NULL; i++) {
        if (strncmp(cmd_table[i].name, linebuf, (size_t)input_len) == 0) {
            if (match_count < (int)(sizeof(matches) / sizeof(matches[0]))) {
                matches[match_count] = cmd_table[i].name;
            }
            if (match_count == 0) {
                first = cmd_table[i].name;
                prefix_len = (int)strlen(first);
            } else {
                prefix_len = shell_common_prefix_len(first, cmd_table[i].name);
            }
            match_count++;
        }
    }

    if (match_count <= 0) {
        return 0;
    }

    if ((match_count == 1) && (first != NULL)) {
        int len;

        len = snprintf(completed, sizeof(completed), "%s ", first);
        if ((len > 0) && (len < (int)sizeof(completed))) {
            shell_set_line(completed);
        }
        return 1;
    }

    if ((first != NULL) && (prefix_len > input_len)) {
        memcpy(completed, first, (size_t)prefix_len);
        completed[prefix_len] = '\0';
        shell_set_line(completed);
        return 1;
    }

    shell_list_candidates(matches, match_count);
    return 1;
}

static int shell_complete_path(void)
{
    char token[64];
    char dir_input[64];
    char dir_display[64];
    char prefix[NAME_MAX];
    char dir_path[64];
    char rebuilt[SHELL_MAX_LINE];
    char candidate_buf[16][NAME_MAX + 2];
    char candidate_name_buf[16][NAME_MAX];
    uint8_t candidate_types[16];
    const char *matches[16];
    struct dirent entries[16];
    const char *slash;
    const char *token_start;
    char *last_space;
    int token_offset;
    int token_len;
    int nread;
    int i;
    int match_count;
    int prefix_len;
    int token_prefix_len;

    last_space = strrchr(linebuf, ' ');
    token_start = (last_space == NULL) ? linebuf : (last_space + 1);
    token_offset = (int)(token_start - linebuf);
    token_len = line_pos - token_offset;
    if (token_len <= 0) {
        return 0;
    }
    if (token_len >= (int)sizeof(token)) {
        return 0;
    }

    memcpy(token, token_start, (size_t)token_len);
    token[token_len] = '\0';

    slash = strrchr(token, '/');
    if (slash != NULL) {
        size_t dir_len;
        size_t prefix_copy_len;

        dir_len = (size_t)(slash - token);
        if (dir_len >= sizeof(dir_input)) {
            return 0;
        }
        memcpy(dir_input, token, dir_len);
        dir_input[dir_len] = '\0';

        prefix_copy_len = strlen(slash + 1);
        if (prefix_copy_len >= sizeof(prefix)) {
            prefix_copy_len = sizeof(prefix) - 1U;
        }
        memcpy(prefix, slash + 1, prefix_copy_len);
        prefix[prefix_copy_len] = '\0';
    } else {
        dir_input[0] = '\0';
        strncpy(prefix, token, sizeof(prefix) - 1U);
        prefix[sizeof(prefix) - 1U] = '\0';
    }

    if (slash == token) {
        strcpy(dir_path, "/");
        strcpy(dir_display, "/");
    } else {
        make_abs_path(dir_path, dir_input);
        strncpy(dir_display, dir_input, sizeof(dir_display) - 1U);
        dir_display[sizeof(dir_display) - 1U] = '\0';
    }

    if (fs_readdir(dir_path, entries, (int)(sizeof(entries) / sizeof(entries[0])), &nread) != 0) {
        return 0;
    }

    match_count = 0;
    prefix_len = 0;
    token_prefix_len = (int)strlen(prefix);

    for (i = 0; i < nread; i++) {
        if (strncmp(entries[i].name, prefix, (size_t)token_prefix_len) == 0) {
            size_t name_len;
            size_t raw_name_len;

            name_len = strlen(entries[i].name);
            raw_name_len = name_len;

            if (raw_name_len >= sizeof(candidate_name_buf[0])) {
                raw_name_len = sizeof(candidate_name_buf[0]) - 1U;
            }
            memcpy(candidate_name_buf[match_count], entries[i].name, raw_name_len);
            candidate_name_buf[match_count][raw_name_len] = '\0';

            if (name_len >= (sizeof(candidate_buf[0]) - 1U)) {
                name_len = sizeof(candidate_buf[0]) - 2U;
            }
            memcpy(candidate_buf[match_count], entries[i].name, name_len);
            if (entries[i].type == FILE_TYPE_DIR) {
                candidate_buf[match_count][name_len++] = '/';
            }
            candidate_buf[match_count][name_len] = '\0';
            matches[match_count] = candidate_buf[match_count];
            candidate_types[match_count] = entries[i].type;

            if (match_count == 0) {
                prefix_len = (int)strlen(candidate_name_buf[match_count]);
            } else {
                prefix_len = shell_common_prefix_len(candidate_name_buf[0], candidate_name_buf[match_count]);
            }

            match_count++;
            if (match_count >= (int)(sizeof(matches) / sizeof(matches[0]))) {
                break;
            }
        }
    }

    if (match_count <= 0) {
        return 0;
    }

    if (match_count == 1) {
        int n;
        const char *suffix;

        suffix = (candidate_types[0] == FILE_TYPE_DIR) ? "/" : " ";

        if (slash != NULL) {
            n = snprintf(rebuilt, sizeof(rebuilt), "%.*s%s%s%s",
                         token_offset,
                         linebuf,
                         dir_display,
                         candidate_name_buf[0],
                         suffix);
        } else {
            n = snprintf(rebuilt, sizeof(rebuilt), "%.*s%s%s",
                         token_offset,
                         linebuf,
                         candidate_name_buf[0],
                         suffix);
        }
        if ((n > 0) && (n < (int)sizeof(rebuilt))) {
            shell_set_line(rebuilt);
        }
        return 1;
    }

    if (prefix_len > token_prefix_len) {
        int n;

        if (slash != NULL) {
            n = snprintf(rebuilt, sizeof(rebuilt), "%.*s%s%.*s",
                         token_offset,
                         linebuf,
                         dir_display,
                         prefix_len,
                         candidate_name_buf[0]);
        } else {
            n = snprintf(rebuilt, sizeof(rebuilt), "%.*s%.*s",
                         token_offset,
                         linebuf,
                         prefix_len,
                         candidate_name_buf[0]);
        }

        if ((n > 0) && (n < (int)sizeof(rebuilt))) {
            shell_set_line(rebuilt);
        }
        return 1;
    }

    shell_list_candidates(matches, match_count);
    return 1;
}

static void shell_try_complete(void)
{
    char *space;

    if (line_pos <= 0) {
        return;
    }

    space = strchr(linebuf, ' ');
    if (space == NULL) {
        (void)shell_complete_command();
    } else {
        (void)shell_complete_path();
    }
}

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

    if (c == '\t') {
        shell_try_complete();
        return;
    }

    if (line_pos < (SHELL_MAX_LINE - 1)) {
        linebuf[line_pos++] = c;
        linebuf[line_pos] = '\0';
        comm_putc(c);
    }
}
