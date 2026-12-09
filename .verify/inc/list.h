#ifndef LIST_H
#define LIST_H
typedef struct list_entry { struct list_entry *prev, *next; } list_entry_t;
static inline void list_init(list_entry_t *e) { e->prev = e->next = e; }
#endif
