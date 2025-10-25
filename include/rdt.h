#ifndef RDT_H
#define RDT_H

#include <stdint.h>
#include <stddef.h>
#include <netinet/in.h>

#define MAX_PAYLOAD_SIZE 1024

// Fixed-size packet structure
typedef struct {
    uint32_t seq_num;
    uint32_t ack_num;
    uint32_t checksum;
    uint32_t flags; // 0x1 = ACK, 0x0 = Data
    uint32_t data_length;
    char data[MAX_PAYLOAD_SIZE];
} rdt_packet_t;

// Context structure for the protocol (acting as the 'object')
typedef struct {
    int sockfd;
    struct sockaddr_in local_addr;
    struct sockaddr_in remote_addr;
    
    int current_seq_num;
    int expected_seq_num;

    double loss_probability;
    double corruption_probability;
    int timeout_ms;
} rdt_protocol_t;

// Initialize the protocol structure
void rdt_init(rdt_protocol_t* protocol);

// Cleanup
void rdt_close(rdt_protocol_t* protocol);

// Initialize connection parameters
// Returns 0 on success, -1 on failure
int rdt_bind(rdt_protocol_t* protocol, int local_port);
void rdt_set_remote(rdt_protocol_t* protocol, const char* remote_host, int remote_port);

// Send data reliably (Stop-and-Wait)
// Returns 0 on success, -1 on fatal error
int rdt_send(rdt_protocol_t* protocol, const char* data, size_t length);

// Receive data (Blocking)
// Returns number of bytes received, or -1 on error
// Buffer must be at least MAX_PAYLOAD_SIZE
int rdt_receive(rdt_protocol_t* protocol, char* buffer, size_t buffer_size);

// Simulation Configuration
void rdt_set_loss_probability(rdt_protocol_t* protocol, double probability);
void rdt_set_corruption_probability(rdt_protocol_t* protocol, double probability);
void rdt_set_timeout(rdt_protocol_t* protocol, int milliseconds);

// Exposed for testing
uint32_t rdt_calculate_checksum(const rdt_packet_t* pkt);

#endif // RDT_H
