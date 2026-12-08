// License: GPLv3
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct Parser Parser;
typedef struct ConPTYBridge ConPTYBridge;

typedef void (*conpty_bridge_input_ready_fn)(void *userdata, size_t nbytes);
typedef void (*conpty_bridge_finished_fn)(void *userdata, bool exited, int exit_code, bool close_requested);

ConPTYBridge *conpty_bridge_spawn(
    const char *command_utf8,
    const char *cwd_utf8,
    const char *env_block_utf8,
    size_t env_block_len,
    uint16_t rows,
    uint16_t cols,
    Parser *parser,
    conpty_bridge_input_ready_fn input_ready,
    conpty_bridge_finished_fn finished,
    void *userdata,
    uint32_t *out_pid,
    char *errbuf,
    size_t errbuf_sz);

bool conpty_bridge_write(ConPTYBridge *bridge, const void *data, size_t size);
bool conpty_bridge_resize(ConPTYBridge *bridge, uint16_t rows, uint16_t cols);
void conpty_bridge_space_available(ConPTYBridge *bridge);
void conpty_bridge_request_close(ConPTYBridge *bridge);
void conpty_bridge_destroy(ConPTYBridge *bridge);
