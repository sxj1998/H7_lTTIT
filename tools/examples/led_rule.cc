struct screen_hook_frame {
    unsigned int tick;
    unsigned int page;
};

int hook(void *ctx)
{
    unsigned int tick;
    struct screen_hook_frame *f;

    f = (struct screen_hook_frame *)&ctx[0];
    tick = f->tick;
    return tick;
}
