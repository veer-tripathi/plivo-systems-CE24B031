/*
 * Receiver for both erasure-code modes in sender.c.
 *
 * Data is delivered immediately. A bounded group ring retains symbols until
 * enough independent rows arrive, then Gaussian elimination over GF(256)
 * reconstructs the originals. Identities handle reordering and duplicates.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET socket_handle;
typedef int socket_result;
#define INVALID_SOCKET_HANDLE INVALID_SOCKET
#define close_socket closesocket
static int socket_runtime_init(void) {
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data);
}
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int socket_handle;
typedef ssize_t socket_result;
#define INVALID_SOCKET_HANDLE (-1)
#define close_socket close
static int socket_runtime_init(void) {
    return 0;
}
#endif

enum {
    FRAME_PAYLOAD_BYTES = 160,
    HARNESS_PACKET_BYTES = 164,
    FEC_MAX_DATA_SYMBOLS = 3,
    FEC_MAX_TOTAL_SYMBOLS = 5,
    WIRE_HEADER_BYTES = 2,
    WIRE_PACKET_BYTES = WIRE_HEADER_BYTES + FRAME_PAYLOAD_BYTES
};

/* GF(256), primitive polynomial x^8+x^4+x^3+x^2+1 (0x11d). */
static uint8_t gf256_mul(uint8_t a, uint8_t b) {
    uint8_t result = 0;
    while (b != 0) {
        if ((b & 1u) != 0) {
            result ^= a;
        }
        b >>= 1u;
        a = (uint8_t)((a << 1u) ^ ((a & 0x80u) ? 0x1du : 0u));
    }
    return result;
}

static uint8_t gf256_pow(uint8_t a, unsigned exponent) {
    uint8_t result = 1;
    while (exponent != 0) {
        if ((exponent & 1u) != 0) {
            result = gf256_mul(result, a);
        }
        a = gf256_mul(a, a);
        exponent >>= 1u;
    }
    return result;
}

static uint8_t gf256_inv(uint8_t a) {
    return gf256_pow(a, 254);
}

static unsigned fec_data_symbol_count(void) {
    const char *configured = getenv("FEC_DATA_COUNT");
    return configured != NULL && configured[0] == '3'
         && configured[1] == '\0' ? 3u : 2u;
}

static unsigned fec_wire_symbol_bits(unsigned data_symbols) {
    return data_symbols == 2 ? 2u : 3u;
}

static uint32_t fec_wire_group(uint16_t token, unsigned data_symbols) {
    return token >> fec_wire_symbol_bits(data_symbols);
}

static unsigned fec_wire_symbol(uint16_t token, unsigned data_symbols) {
    unsigned bits = fec_wire_symbol_bits(data_symbols);
    return token & ((1u << bits) - 1u);
}

static void fec_coefficients(unsigned symbol, unsigned data_symbols,
                             uint8_t row[3]) {
    row[0] = row[1] = row[2] = 0;
    if (symbol < data_symbols) {
        row[symbol] = 1;
    } else if (symbol == data_symbols) {
        for (unsigned i = 0; i < data_symbols; ++i) {
            row[i] = 1;
        }
    } else {
        row[0] = 1;
        row[1] = 2;
        if (data_symbols == 3) {
            row[2] = 4;
        }
    }
}

enum { GROUP_RING_SIZE = 256 };

struct group_state {
    uint32_t id;
    uint8_t active;
    uint8_t received[FEC_MAX_TOTAL_SYMBOLS];
    uint8_t delivered[FEC_MAX_DATA_SYMBOLS];
    uint8_t count;
    uint8_t symbols[FEC_MAX_TOTAL_SYMBOLS][FRAME_PAYLOAD_BYTES];
};

static struct group_state groups[GROUP_RING_SIZE];
static unsigned configured_data_symbols;

static struct group_state *find_group(uint32_t group_id) {
    struct group_state *group = &groups[group_id % GROUP_RING_SIZE];

    /* A very late duplicate must not overwrite a newer group in this slot. */
    if (group->active && group->id > group_id) {
        return NULL;
    }
    if (!group->active || group->id != group_id) {
        memset(group, 0, sizeof *group);
        group->active = 1;
        group->id = group_id;
    }
    return group;
}

static void deliver_frame(socket_handle fd, const struct sockaddr_in *player,
                          struct group_state *group, unsigned index,
                          const uint8_t payload[FRAME_PAYLOAD_BYTES]) {
    if (index >= configured_data_symbols || group->delivered[index]) {
        return;
    }

    uint8_t packet[HARNESS_PACKET_BYTES];
    uint32_t seq = group->id * configured_data_symbols + index;
    uint32_t net_seq = htonl(seq);
    memcpy(packet, &net_seq, sizeof net_seq);
    memcpy(packet + sizeof net_seq, payload, FRAME_PAYLOAD_BYTES);

    socket_result sent = sendto(fd, (const char *)packet, (int)sizeof packet, 0,
                                (const struct sockaddr *)player,
                                (int)sizeof *player);
    if (sent == (socket_result)sizeof packet) {
        group->delivered[index] = 1;
    } else {
        perror("send player");
    }
}

static int decode_group(struct group_state *group,
                        uint8_t output[3][FRAME_PAYLOAD_BYTES]) {
    uint8_t matrix[3][3];
    uint8_t rhs[3][FRAME_PAYLOAD_BYTES];
    unsigned selected = 0;

    unsigned total_symbols = configured_data_symbols + 2;
    for (unsigned symbol = 0;
         symbol < total_symbols && selected < configured_data_symbols;
         ++symbol) {
        if (!group->received[symbol]) {
            continue;
        }
        fec_coefficients(symbol, configured_data_symbols, matrix[selected]);
        memcpy(rhs[selected], group->symbols[symbol], FRAME_PAYLOAD_BYTES);
        ++selected;
    }
    if (selected < configured_data_symbols) {
        return -1;
    }

    for (unsigned column = 0; column < configured_data_symbols; ++column) {
        unsigned pivot = column;
        while (pivot < configured_data_symbols
                && matrix[pivot][column] == 0) {
            ++pivot;
        }
        if (pivot == configured_data_symbols) {
            return -1;
        }
        if (pivot != column) {
            for (unsigned j = 0; j < configured_data_symbols; ++j) {
                uint8_t tmp = matrix[column][j];
                matrix[column][j] = matrix[pivot][j];
                matrix[pivot][j] = tmp;
            }
            for (size_t j = 0; j < FRAME_PAYLOAD_BYTES; ++j) {
                uint8_t tmp = rhs[column][j];
                rhs[column][j] = rhs[pivot][j];
                rhs[pivot][j] = tmp;
            }
        }

        uint8_t inverse = gf256_inv(matrix[column][column]);
        for (unsigned j = 0; j < configured_data_symbols; ++j) {
            matrix[column][j] = gf256_mul(matrix[column][j], inverse);
        }
        for (size_t j = 0; j < FRAME_PAYLOAD_BYTES; ++j) {
            rhs[column][j] = gf256_mul(rhs[column][j], inverse);
        }

        for (unsigned row = 0; row < configured_data_symbols; ++row) {
            if (row == column || matrix[row][column] == 0) {
                continue;
            }
            uint8_t factor = matrix[row][column];
            for (unsigned j = 0; j < configured_data_symbols; ++j) {
                matrix[row][j] ^= gf256_mul(factor, matrix[column][j]);
            }
            for (size_t j = 0; j < FRAME_PAYLOAD_BYTES; ++j) {
                rhs[row][j] ^= gf256_mul(factor, rhs[column][j]);
            }
        }
    }

    memcpy(output, rhs,
           configured_data_symbols * FRAME_PAYLOAD_BYTES);
    return 0;
}

static void try_recovery(socket_handle out_fd,
                         const struct sockaddr_in *player,
                         struct group_state *group) {
    if (group->count < configured_data_symbols) {
        return;
    }
    int all_delivered = 1;
    for (unsigned i = 0; i < configured_data_symbols; ++i) {
        all_delivered = all_delivered && group->delivered[i];
    }
    if (all_delivered) {
        return;
    }

    uint8_t recovered[3][FRAME_PAYLOAD_BYTES];
    if (decode_group(group, recovered) != 0) {
        return;
    }

    for (unsigned i = 0; i < configured_data_symbols; ++i) {
        if (!group->received[i]) {
            memcpy(group->symbols[i], recovered[i], FRAME_PAYLOAD_BYTES);
            group->received[i] = 1;
            ++group->count;
        }
        deliver_frame(out_fd, player, group, i, recovered[i]);
    }
}

int main(void) {
    if (socket_runtime_init() != 0) {
        fprintf(stderr, "socket runtime initialization failed\n");
        return 1;
    }
    configured_data_symbols = fec_data_symbol_count();

    socket_handle in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (in_fd == INVALID_SOCKET_HANDLE) {
        perror("socket input");
        return 1;
    }

    struct sockaddr_in in_addr = {0};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47002);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47002");
        close_socket(in_fd);
        return 1;
    }

    socket_handle out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (out_fd == INVALID_SOCKET_HANDLE) {
        perror("socket output");
        close_socket(in_fd);
        return 1;
    }

    struct sockaddr_in player = {0};
    player.sin_family = AF_INET;
    player.sin_port = htons(47020);
    player.sin_addr.s_addr = inet_addr("127.0.0.1");

    uint8_t packet[2048];
    for (;;) {
        socket_result n = recvfrom(in_fd, (char *)packet, (int)sizeof packet, 0,
                                   NULL, NULL);
        if (n != (socket_result)WIRE_PACKET_BYTES) {
            continue;
        }

        uint16_t net_token;
        memcpy(&net_token, packet, sizeof net_token);
        uint16_t token = ntohs(net_token);
        uint32_t group_id = fec_wire_group(token, configured_data_symbols);
        unsigned symbol = fec_wire_symbol(token, configured_data_symbols);
        if (symbol >= configured_data_symbols + 2u) {
            continue;
        }

        struct group_state *group = find_group(group_id);
        if (group == NULL || group->received[symbol]) {
            continue;
        }

        memcpy(group->symbols[symbol], packet + WIRE_HEADER_BYTES,
               FRAME_PAYLOAD_BYTES);
        group->received[symbol] = 1;
        ++group->count;

        if (symbol < configured_data_symbols) {
            deliver_frame(out_fd, &player, group, symbol,
                          group->symbols[symbol]);
        }
        try_recovery(out_fd, &player, group);
    }
}
