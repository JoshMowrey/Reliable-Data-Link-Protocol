#include "rdt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <assert.h>

void test_crc_logic() {
    printf("--- Testing CRC-16 Logic ---\n");
    
    rdt_packet_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    
    pkt.seq_num = 1;
    pkt.data_length = 5;
    memcpy(pkt.data, "TEST", 5);
    
    uint32_t original_crc = rdt_calculate_checksum(&pkt);
    printf("Original CRC: 0x%04X\n", original_crc);
    
    // Test Single Bit Flip in Data
    pkt.data[0] ^= 0x01; // Flip first bit
    uint32_t corrupted_crc = rdt_calculate_checksum(&pkt);
    printf("Corrupted CRC: 0x%04X\n", corrupted_crc);
    
    if (original_crc == corrupted_crc) {
        fprintf(stderr, "CRC Check FAILED: Bit flip not detected!\n");
        exit(1);
    } else {
        printf("CRC Check PASSED: Bit flip detected.\n");
    }
    
    printf("----------------------------\n");
}

void* run_receiver(void* arg) {
    (void)arg;
    rdt_protocol_t receiver;
    rdt_init(&receiver);
    
    if (rdt_bind(&receiver, 8081) < 0) {
        return NULL;
    }

    printf("Receiver started on 8081...\n");

    char buffer[MAX_PAYLOAD_SIZE];
    for (int i = 0; i < 5; ++i) {
        memset(buffer, 0, MAX_PAYLOAD_SIZE);
        int bytes = rdt_receive(&receiver, buffer, MAX_PAYLOAD_SIZE - 1); // -1 for null terminator safety in print
        if (bytes > 0) {
            printf("Receiver Got: %s\n", buffer);
        }
    }
    
    rdt_close(&receiver);
    return NULL;
}

void* run_sender(void* arg) {
    (void)arg;
    // Give receiver time to start
    usleep(500000); // 500ms

    rdt_protocol_t sender;
    rdt_init(&sender);
    
    if (rdt_bind(&sender, 8080) < 0) return NULL;
    rdt_set_remote(&sender, "127.0.0.1", 8081);
    
    rdt_set_loss_probability(&sender, 0.2);
    rdt_set_corruption_probability(&sender, 0.2);
    rdt_set_timeout(&sender, 500);

    char msg[128];
    for (int i = 0; i < 5; ++i) {
        snprintf(msg, sizeof(msg), "Message #%d", i);
        
        printf("Sender: Sending '%s'...\n", msg);
        rdt_send(&sender, msg, strlen(msg));
        printf("Sender: Delivered '%s'\n", msg);
    }

    rdt_close(&sender);
    return NULL;
}

int main() {
    test_crc_logic();

    printf("Starting Threaded RDT Stop-and-Wait Test (C Implementation)\n");
    printf("Simulating 20%% Packet Loss and 20%% Bit Corruption\n");
    
    pthread_t t_recv, t_send;

    pthread_create(&t_recv, NULL, run_receiver, NULL);
    pthread_create(&t_send, NULL, run_sender, NULL);

    pthread_join(t_recv, NULL);
    pthread_join(t_send, NULL);

    return 0;
}
