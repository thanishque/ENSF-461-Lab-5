#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stddef.h>
#include "myalloc.h"

void* _arena_start = NULL;
size_t _arena_size = 0;
node_t* head = NULL;
int statusno = 0;

// helper to round size to page boundary
static size_t adjust_to_page(size_t size) {
    long page_size = getpagesize();
    if (size % page_size != 0)
        size = ((size / page_size) + 1) * page_size;
    return size;
}

// initialize arena and set up first free chunk
int myinit(size_t size) {
    // handle invalid or huge size, including wrapped -1
    if (size == 0 || size > MAX_ARENA_SIZE)
        return ERR_BAD_ARGUMENTS;

    size = adjust_to_page(size);
    _arena_start = mmap(NULL, size, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

    if (_arena_start == MAP_FAILED) {
        _arena_start = NULL;
        return ERR_SYSCALL_FAILED;
    }

    _arena_size = size;
    head = (node_t*)_arena_start;
    head->size = size - sizeof(node_t);
    head->is_free = 1;
    head->fwd = NULL;
    head->bwd = NULL;

    return (int)_arena_size;
}

// free the whole arena
int mydestroy(void) {
    if (_arena_start == NULL)
        return ERR_UNINITIALIZED;

    int res = munmap(_arena_start, _arena_size);
    if (res != 0)
        return ERR_SYSCALL_FAILED;

    _arena_start = NULL;
    _arena_size = 0;
    head = NULL;
    return 0;
}

// allocate memory inside arena
void* myalloc(size_t size) {
    if (head == NULL) {
        statusno = ERR_UNINITIALIZED;
        return NULL;
    }

    node_t* curr = head;
    while (curr != NULL) {
        if (curr->is_free && curr->size >= size) {
            size_t remaining = curr->size - size;

            // split if enough space for another header + data
            if (remaining > sizeof(node_t)) {
                node_t* new_chunk = (node_t*)((char*)curr + sizeof(node_t) + size);
                new_chunk->size = remaining - sizeof(node_t);
                new_chunk->is_free = 1;
                new_chunk->bwd = curr;
                new_chunk->fwd = curr->fwd;

                if (curr->fwd)
                    curr->fwd->bwd = new_chunk;

                curr->fwd = new_chunk;
                curr->size = size;
            }

            curr->is_free = 0;
            statusno = 0;
            return (void*)((char*)curr + sizeof(node_t));
        }
        curr = curr->fwd;
    }

    statusno = ERR_OUT_OF_MEMORY;
    return NULL;
}

// free and coalesce adjacent free chunks
void myfree(void* ptr) {
    if (ptr == NULL)
        return;

    node_t* curr = (node_t*)((char*)ptr - sizeof(node_t));
    curr->is_free = 1;

    // merge backward if previous is free
    if (curr->bwd && curr->bwd->is_free) {
        node_t* prev = curr->bwd;
        prev->size += sizeof(node_t) + curr->size;
        prev->fwd = curr->fwd;
        if (curr->fwd)
            curr->fwd->bwd = prev;
        curr = prev;
    }

    // merge forward if next is free
    if (curr->fwd && curr->fwd->is_free) {
        node_t* next = curr->fwd;
        curr->size += sizeof(node_t) + next->size;
        curr->fwd = next->fwd;
        if (next->fwd)
            next->fwd->bwd = curr;
    }
}
