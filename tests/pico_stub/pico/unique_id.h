#ifndef PICO_UNIQUE_ID_H
#define PICO_UNIQUE_ID_H
#include <stdint.h>
#include <stddef.h>
#ifndef PICO_UNIQUE_BOARD_ID_SIZE_BYTES
#define PICO_UNIQUE_BOARD_ID_SIZE_BYTES 8
#endif
static inline void pico_get_unique_board_id_string(char *id, size_t len) { if (len) id[0] = 0; }
#endif
