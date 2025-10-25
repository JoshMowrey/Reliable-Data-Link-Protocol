#include "rdt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/time.h>
#include <time.h>

// Helper prototypes
static uint32_t calculate_checksum(const rdt_packet_t* pkt);
static void apply_corruption(rdt_protocol_t* protocol, rdt_packet_t* pkt);
static int should_drop(rdt_protocol_t* protocol);
static int wait_for_ack(rdt_protocol_t* protocol, int seq_num);
static void send_ack(rdt_protocol_t* protocol, int seq_num);

void rdt_init(rdt_protocol_t* protocol) {
    if (!protocol) return;
    memset(protocol, 0, sizeof(rdt_protocol_t));
    
    protocol->sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (protocol->sockfd < 0) {
        perror("socket creation failed");
    }

    protocol->current_seq_num = 0;
    protocol->expected_seq_num = 0;
    protocol->timeout_ms = 1000;
    
    // Seed random number generator
    srand(time(NULL));
}

void rdt_close(rdt_protocol_t* protocol) {
    if (protocol && protocol->sockfd >= 0) {
        close(protocol->sockfd);
        protocol->sockfd = -1;
    }
}

int rdt_bind(rdt_protocol_t* protocol, int local_port) {
    if (!protocol) return -1;

    memset(&protocol->local_addr, 0, sizeof(protocol->local_addr));
    protocol->local_addr.sin_family = AF_INET;
    protocol->local_addr.sin_addr.s_addr = INADDR_ANY;
    protocol->local_addr.sin_port = htons(local_port);

    if (bind(protocol->sockfd, (const struct sockaddr *)&protocol->local_addr, sizeof(protocol->local_addr)) < 0) {
        perror("bind failed");
        return -1;
    }
    printf("[RDT] Bound to port %d\n", local_port);
    return 0;
}

void rdt_set_remote(rdt_protocol_t* protocol, const char* remote_host, int remote_port) {
    if (!protocol) return;

    memset(&protocol->remote_addr, 0, sizeof(protocol->remote_addr));
    protocol->remote_addr.sin_family = AF_INET;
    protocol->remote_addr.sin_port = htons(remote_port);
    inet_pton(AF_INET, remote_host, &protocol->remote_addr.sin_addr);
}

void rdt_set_loss_probability(rdt_protocol_t* protocol, double probability) {
    if (protocol) protocol->loss_probability = probability;
}

void rdt_set_corruption_probability(rdt_protocol_t* protocol, double probability) {
    if (protocol) protocol->corruption_probability = probability;
}

void rdt_set_timeout(rdt_protocol_t* protocol, int milliseconds) {
    if (protocol) protocol->timeout_ms = milliseconds;
}

// Helper for CRC-16 calculation (Polynomial: 0x8005)
static uint16_t crc16_update(uint16_t crc, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; ++j) {
            if (crc & 0x8000)
                crc = (crc << 1) ^ 0x8005;
            else
                crc <<= 1;
        }
    }
    return crc;
}

uint32_t rdt_calculate_checksum(const rdt_packet_t* pkt) {
    // NOTE: Switched from simple summation to CRC-16.
    // The previous summation algorithm was insufficient for detecting
    // certain burst errors. CRC-16 provides robust 100% detection for
    // single-bit errors and better coverage for burst corruptions.
    
    uint16_t crc = 0;
    
    crc = crc16_update(crc, (const uint8_t*)&pkt->seq_num, sizeof(pkt->seq_num));
    crc = crc16_update(crc, (const uint8_t*)&pkt->ack_num, sizeof(pkt->ack_num));
    crc = crc16_update(crc, (const uint8_t*)&pkt->flags, sizeof(pkt->flags));
    crc = crc16_update(crc, (const uint8_t*)&pkt->data_length, sizeof(pkt->data_length));
    
    if (pkt->data_length > 0) {
        crc = crc16_update(crc, (const uint8_t*)pkt->data, pkt->data_length);
    }
    
    return (uint32_t)crc;
}

static void apply_corruption(rdt_protocol_t* protocol, rdt_packet_t* pkt) {
    if (protocol->corruption_probability <= 0.0) return;

    double r = (double)rand() / (double)RAND_MAX;
    if (r < protocol->corruption_probability) {
         printf("[RDT] SIMULATION: Corrupting packet bit.\n");
         if (pkt->data_length > 0) {
             pkt->data[0] ^= 0x01;
         } else {
             pkt->seq_num ^= 0xFFFFFFFF;
         }
    }
}

static int should_drop(rdt_protocol_t* protocol) {
    if (protocol->loss_probability <= 0.0) return 0;
    double r = (double)rand() / (double)RAND_MAX;
    return r < protocol->loss_probability;
}

int rdt_send(rdt_protocol_t* protocol, const char* data, size_t length) {
    if (length > MAX_PAYLOAD_SIZE) {
        fprintf(stderr, "Data too large\n");
        return -1;
    }

    rdt_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.seq_num = protocol->current_seq_num;
    pkt.flags = 0;
    pkt.data_length = length;
    memcpy(pkt.data, data, length);
    
    pkt.checksum = rdt_calculate_checksum(&pkt);

    while (1) {
        rdt_packet_t to_send = pkt;
        apply_corruption(protocol, &to_send);

        if (!should_drop(protocol)) {
            sendto(protocol->sockfd, &to_send, sizeof(to_send), 0, 
                   (const struct sockaddr *)&protocol->remote_addr, sizeof(protocol->remote_addr));
        } else {
            printf("[RDT] SIMULATION: Packet dropped.\n");
        }

        if (wait_for_ack(protocol, protocol->current_seq_num)) {
            protocol->current_seq_num = 1 - protocol->current_seq_num;
            return 0;
        } else {
            printf("[RDT] Timeout or Bad ACK. Retransmitting...\n");
        }
    }
}

static int wait_for_ack(rdt_protocol_t* protocol, int seq_num) {
    struct timeval tv;
    tv.tv_sec = protocol->timeout_ms / 1000;
    tv.tv_usec = (protocol->timeout_ms % 1000) * 1000;
    
    setsockopt(protocol->sockfd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);

    rdt_packet_t ack_pkt;
    struct sockaddr_in from_addr;
    socklen_t addr_len = sizeof(from_addr);

    while (1) {
        ssize_t n = recvfrom(protocol->sockfd, &ack_pkt, sizeof(ack_pkt), 0,
                           (struct sockaddr *)&from_addr, &addr_len);
        
        if (n < 0) {
            return 0; // Timeout/Error
        }

        uint32_t received_checksum = ack_pkt.checksum;
        ack_pkt.checksum = 0;
        if (rdt_calculate_checksum(&ack_pkt) != received_checksum) {
            printf("[RDT] Received corrupted ACK.\n");
            continue;
        }

        if (ack_pkt.flags == 1 && ack_pkt.ack_num == seq_num) {
            return 1;
        }
    }
}

static void send_ack(rdt_protocol_t* protocol, int seq_num) {
    rdt_packet_t ack;
    memset(&ack, 0, sizeof(ack));
    ack.flags = 1;
    ack.ack_num = seq_num;
    ack.data_length = 0;
    
    ack.checksum = rdt_calculate_checksum(&ack);
    
    if (should_drop(protocol)) {
         printf("[RDT] SIMULATION: Dropped ACK.\n");
         return;
    }

    sendto(protocol->sockfd, &ack, sizeof(ack), 0,
           (const struct sockaddr *)&protocol->remote_addr, sizeof(protocol->remote_addr));
}

int rdt_receive(rdt_protocol_t* protocol, char* buffer, size_t buffer_size) {
    rdt_packet_t pkt;
    struct sockaddr_in from_addr;
    socklen_t addr_len = sizeof(from_addr);

    struct timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    setsockopt(protocol->sockfd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof tv);

    while (1) {
        ssize_t n = recvfrom(protocol->sockfd, &pkt, sizeof(pkt), 0,
                           (struct sockaddr *)&from_addr, &addr_len);
        
        if (n > 0) {
            uint32_t received_checksum = pkt.checksum;
            pkt.checksum = 0;
            
            if (rdt_calculate_checksum(&pkt) != received_checksum) {
                printf("[RDT] Received corrupted packet. Dropping.\n");
                continue; 
            }

            if (pkt.seq_num == protocol->expected_seq_num) {
                protocol->remote_addr = from_addr; 
                
                send_ack(protocol, protocol->expected_seq_num);
                protocol->expected_seq_num = 1 - protocol->expected_seq_num;
                
                size_t copy_len = (pkt.data_length < buffer_size) ? pkt.data_length : buffer_size;
                memcpy(buffer, pkt.data, copy_len);
                return copy_len;
            } else {
                printf("[RDT] Duplicate packet %d. Resending ACK.\n", pkt.seq_num);
                protocol->remote_addr = from_addr;
                send_ack(protocol, pkt.seq_num);
            }
        }
    }
}
