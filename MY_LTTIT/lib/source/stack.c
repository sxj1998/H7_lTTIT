#include "stack.h"
#include <stddef.h>

void stack_push(struct list_node *head, struct list_node *node)
{
    list_add_next(head, node);
}

struct list_node *stack_pop(struct list_node *head)
{
    struct list_node *top;

    if (list_empty(head)) {
        return NULL;
    }

    top = head->next;
    list_remove(top);
    return top;
}
