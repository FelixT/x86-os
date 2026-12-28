#ifndef API_MSG_H
#define API_MSG_H

#include <stdint.h>
#include "kobj.h"

#define MSG_ERR_BASE 0xFFFFFF00
#define MSG_IS_ERR(x) ((uint32_t)(x) >= MSG_ERR_BASE)

#define MSG_PORT_NAME_LEN 32
#define MSG_MAX_HANDLES 4

// per message flags (msg_send/msg_read)
#define MSG_EXPECT_REPLY (1u<<0) // on client_reserves, client sends with this will reserve a reply slot so the server isn't blocked responding
#define MSG_LAST_MSG (1u<<1) // reading last message in queue (msg_read)
#define MSG_REPLY (1u<<2) // send is reply to MSG_EXPECT_REPLY request - releases the reserved slot

// channel notification flags
#define MSG_FLAG_CLOSED (1u<<0)

// msg per handle flags
#define MSG_HANDLE_MOVE (1u<<0) // releases senders handle on success

// signals - hardcoded bits (for now)
#define MSG_SIGNAL_TIMER (1u << 1)
#define MSG_SIGNAL_IRQ (1u << 2)

typedef enum {
   MSG_READ_EMPTY = 0,
   MSG_ERR_NO_PRIVILEGE = -1,
   MSG_ERR_DENIED = -2,
   MSG_ERR_NAME_TAKEN = -3,
   MSG_ERR_PORT_NOT_FOUND = -4,
   MSG_ERR_CHANNEL_NOT_FOUND = -5,
   MSG_ERR_SELF = -6, // task can't connect to self
   MSG_ERR_LIMIT = -7,
   MSG_ERR_PORT_FULL = -8, // no free channels
   MSG_ERR_NOMEM = -9,
   MSG_ERR_BUF_TOO_SMALL = -10,
   MSG_ERR_QUEUE_FULL = -11,
   MSG_ERR_INVALID_BUF = -12,
   MSG_ERR_TOO_LONG = -13,
   MSG_ERR_EMPTY_MSG = -14,
   MSG_ERR_INVALID_TASK = -15,
   MSG_ERR_RECEIVE_QUEUE_FULL = -16, // with client_reserves, the server has no free queue slots to send a reply,
   MSG_ERR_PEER_DISCONNECTED = -17,
   MSG_ERR_DISCONNECTED = -18,
   MSG_ERR_MSG_NOT_FOUND = -19, // msg_reply - call_uid not found
   MSG_ERR_TIMEOUT = -20,
   MSG_ERR_INVALID_MSG = -21, // invalid msg_t* or buffer
   MSG_ERR_TOO_MANY_HANDLES = -22,
   MSG_ERR_PEER_INVALID_BUF = -23,
   MSG_ERR_INVALID_HANDLES = -24,
   MSG_ERR_PEER_INVALID_HANDLES = -25,
   MSG_ERR_PEER_INVALID_MSG = -26, // receiver's msg_recv_t* became invalid
   MSG_ERR_PEER_TOO_MANY_HANDLES = -27, // peer sent more handles than could be delivered, e.g. receive handle_count too small for a MSG_HANDLE_MOVE
   MSG_ERR_HANDLE_FAIL = -28, // invalid handle/couldn't create handle
   MSG_ERR_PEER_HANDLE_FAIL = -29, // invalid handle/couldn't create handle for peer
   MSG_ERR_INVALID_CALLID = -30,
   MSG_ERR_CHANNEL_BUSY = -31
} msg_err_t;

typedef struct msg_send_t {
   void *buffer;
   int size;
   msg_handle_t *handles;
   int handle_count;
} msg_send_t;

typedef struct msg_recv_t {
   void *buffer;
   int buffer_size;
   handle_t *handles;
   int handle_count; // max handles to receive
   // written by kernel on reply/receive
   int bytes_received;
   int sent_size; // msg size as sent
   int handles_sent;
   int handles_received;
   uint32_t call_uid; // set on receive
   uint32_t flags; // channel flags if conn_h != 0, otherwise signal flags
   handle_t conn_h; // conn handle the message or flags came from (0 for none/signal)
   uint32_t message_flags;
} msg_recv_t;

#endif