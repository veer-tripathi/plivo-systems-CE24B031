/*
 * Low-latency systematic erasure-code sender.
 *
 * Default: two source frames, one parity for every group, and a second
 * independent parity for eleven of every twelve groups. A packed two-byte
 * token keeps the wire rate below 2x. P1 is sent immediately by default;
 * FEC_P1_TIMING=delayed or hybrid enables benchmark alternatives. Set
 * FEC_DATA_COUNT=3 to run the original three-data/two-parity comparison mode.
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

static unsigned fec_data_symbol_count(void) {
    const char *configured = getenv("FEC_DATA_COUNT");
    return configured != NULL && configured[0] == '3'
         && configured[1] == '\0' ? 3u : 2u;
}

static int fec_send_second_parity(unsigned data_symbols, uint32_t group) {
    if (data_symbols == 3) {
        return 1;
    }
    if (group == 0) {
        return 0;
    }

    /*
     * Skip one P1 in every twelve-group block. Mixing the block index spreads
     * the weak group while the group-zero reserve keeps every prefix < 2x.
     */
    uint32_t block = (group - 1u) / 12u;
    unsigned position = (unsigned)((group - 1u) % 12u);
    uint32_t mixed = block + 0x9e3779b9u;
    mixed ^= mixed >> 16u;
    mixed *= 0x7feb352du;
    mixed ^= mixed >> 15u;
    mixed *= 0x846ca68bu;
    mixed ^= mixed >> 16u;
    return position != mixed % 12u;
}

static unsigned fec_wire_symbol_bits(unsigned data_symbols) {
    return data_symbols == 2 ? 2u : 3u;
}

static uint32_t fec_wire_group_mask(unsigned data_symbols) {
    return (1u << (16u - fec_wire_symbol_bits(data_symbols))) - 1u;
}

static uint16_t fec_wire_token(uint32_t group, unsigned symbol,
                               unsigned data_symbols) {
    unsigned bits = fec_wire_symbol_bits(data_symbols);
    uint32_t mask = fec_wire_group_mask(data_symbols);
    return (uint16_t)(((group & mask) << bits) | symbol);
}

enum p1_timing_mode {
    P1_DELAYED,
    P1_IMMEDIATE,
    P1_HYBRID
};

static enum p1_timing_mode configured_p1_timing(void) {
    const char *mode = getenv("FEC_P1_TIMING");
    if (mode != NULL && strcmp(mode, "delayed") == 0) {
        return P1_DELAYED;
    }
    if (mode != NULL && strcmp(mode, "hybrid") == 0) {
        return P1_HYBRID;
    }
    return P1_IMMEDIATE;
}

static int send_p1_immediately(enum p1_timing_mode mode, uint32_t group) {
    if (mode == P1_IMMEDIATE) {
        return 1;
    }
    /* Hybrid lowers latency for 2/3 of groups and interleaves the remainder. */
    return mode == P1_HYBRID && group % 3u != 2u;
}

static int send_wire_packet(socket_handle fd, const struct sockaddr_in *relay,
                            uint32_t group, unsigned symbol,
                            unsigned data_symbols,
                            const uint8_t payload[FRAME_PAYLOAD_BYTES]) {
    uint8_t packet[WIRE_PACKET_BYTES];
    uint16_t token = fec_wire_token(group, symbol, data_symbols);
    uint16_t net_token = htons(token);

    memcpy(packet, &net_token, sizeof net_token);
    memcpy(packet + WIRE_HEADER_BYTES, payload, FRAME_PAYLOAD_BYTES);

    socket_result sent = sendto(fd, (const char *)packet, (int)sizeof packet, 0,
                                (const struct sockaddr *)relay,
                                (int)sizeof *relay);
    return sent == (socket_result)sizeof packet ? 0 : -1;
}

static long expected_frame_count(void) {
    const char *duration = getenv("DURATION_S");
    if (duration == NULL) {
        return -1;
    }
    double seconds = strtod(duration, NULL);
    return seconds > 0.0 ? (long)(seconds * 1000.0 / 20.0) : -1;
}

int main(void) {
    if (socket_runtime_init() != 0) {
        fprintf(stderr, "socket runtime initialization failed\n");
        return 1;
    }

    socket_handle in_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (in_fd == INVALID_SOCKET_HANDLE) {
        perror("socket input");
        return 1;
    }

    struct sockaddr_in in_addr = {0};
    in_addr.sin_family = AF_INET;
    in_addr.sin_port = htons(47010);
    in_addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    if (bind(in_fd, (struct sockaddr *)&in_addr, sizeof in_addr) < 0) {
        perror("bind 47010");
        close_socket(in_fd);
        return 1;
    }

    socket_handle out_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (out_fd == INVALID_SOCKET_HANDLE) {
        perror("socket output");
        close_socket(in_fd);
        return 1;
    }

    struct sockaddr_in relay = {0};
    relay.sin_family = AF_INET;
    relay.sin_port = htons(47001);
    relay.sin_addr.s_addr = inet_addr("127.0.0.1");

    uint8_t input[2048];
    uint8_t group_data[FEC_MAX_DATA_SYMBOLS][FRAME_PAYLOAD_BYTES] = {{0}};
    uint8_t have_data[FEC_MAX_DATA_SYMBOLS] = {0};
    uint32_t current_group = 0;
    int current_group_valid = 0;

    uint8_t pending_parity[FRAME_PAYLOAD_BYTES];
    uint32_t pending_group = 0;
    int have_pending_parity = 0;
    const long total_frames = expected_frame_count();
    const unsigned data_symbols = fec_data_symbol_count();
    const enum p1_timing_mode p1_timing = configured_p1_timing();

    for (;;) {
        socket_result n = recvfrom(in_fd, (char *)input, (int)sizeof input, 0,
                                   NULL, NULL);
        if (n != (socket_result)HARNESS_PACKET_BYTES) {
            continue;
        }

        uint32_t net_seq;
        memcpy(&net_seq, input, sizeof net_seq);
        uint32_t seq = ntohl(net_seq);
        uint32_t group = seq / data_symbols;
        uint8_t index = (uint8_t)(seq % data_symbols);
        const uint8_t *payload = input + sizeof net_seq;

        /*
         * Put the newest data packet ahead of the previous group's delayed
         * parity, separating a group's P0 and P1 in relay packet order.
         */
        if (send_wire_packet(out_fd, &relay, group, index, data_symbols,
                             payload) != 0) {
            perror("send data");
        }
        if (have_pending_parity) {
            if (send_wire_packet(out_fd, &relay, pending_group,
                                 data_symbols + 1u, data_symbols,
                                 pending_parity) != 0) {
                perror("send parity 1");
            }
            have_pending_parity = 0;
        }

        if (!current_group_valid || current_group != group) {
            current_group = group;
            current_group_valid = 1;
            memset(have_data, 0, sizeof have_data);
        }
        memcpy(group_data[index], payload, FRAME_PAYLOAD_BYTES);
        have_data[index] = 1;

        int group_complete = index + 1u == data_symbols;
        for (unsigned i = 0; i < data_symbols; ++i) {
            group_complete = group_complete && have_data[i];
        }
        if (group_complete) {
            uint8_t parity0[FRAME_PAYLOAD_BYTES];
            for (size_t i = 0; i < FRAME_PAYLOAD_BYTES; ++i) {
                parity0[i] = group_data[0][i] ^ group_data[1][i];
                pending_parity[i] = group_data[0][i]
                                  ^ gf256_mul(2, group_data[1][i]);
                if (data_symbols == 3) {
                    parity0[i] ^= group_data[2][i];
                    pending_parity[i] ^= gf256_mul(4, group_data[2][i]);
                }
            }
            if (send_wire_packet(out_fd, &relay, group, data_symbols,
                                 data_symbols, parity0) != 0) {
                perror("send parity 0");
            }
            if (fec_send_second_parity(data_symbols, group)) {
                if (send_p1_immediately(p1_timing, group)) {
                    if (send_wire_packet(out_fd, &relay, group,
                                         data_symbols + 1u, data_symbols,
                                         pending_parity) != 0) {
                        perror("send immediate parity 1");
                    }
                } else {
                    pending_group = group;
                    have_pending_parity = 1;
                }
            }
        }

        /*
         * No next frame follows the final group, so flush its delayed parity.
         */
        if (have_pending_parity && total_frames > 0
                && (long)seq + 1 >= total_frames) {
            if (send_wire_packet(out_fd, &relay, pending_group,
                                 data_symbols + 1u, data_symbols,
                                 pending_parity) != 0) {
                perror("send final parity 1");
            }
            have_pending_parity = 0;
        }

        /*
         * If a nonstandard duration ends on half of a two-frame group, give
         * that final systematic frame a second independently impaired send.
         */
        if (data_symbols == 2 && index == 0 && total_frames > 0
                && (long)seq + 1 >= total_frames) {
            if (send_wire_packet(out_fd, &relay, group, index, data_symbols,
                                 payload) != 0) {
                perror("send final partial duplicate");
            }
        }
    }
}
