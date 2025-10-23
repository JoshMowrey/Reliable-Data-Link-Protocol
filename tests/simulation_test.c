#include "rdt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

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
    printf("Starting Threaded RDT Stop-and-Wait Test (C Implementation)\n");
    printf("Simulating 20%% Packet Loss and 20%% Bit Corruption\n");
    
    pthread_t t_recv, t_send;

    pthread_create(&t_recv, NULL, run_receiver, NULL);
    pthread_create(&t_send, NULL, run_sender, NULL);

    pthread_join(t_recv, NULL);
    pthread_join(t_send, NULL);

    return 0;
}
