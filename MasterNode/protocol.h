#pragma once
#include <stdint.h>
// Shared by all three nodes: copy this file into each sketch folder
#define PKT_MAGIC 0x53484B31UL

enum NodeId  : uint8_t { NODE_OUTSIDE = 1, NODE_DOOR = 2 };
enum MsgType : uint8_t {
  MSG_AUTH_OK = 1,    // Node 1: correct passcode
  MSG_AUTH_LOCKOUT,   // Node 1: 3 wrong passcodes
  MSG_MODE_HOME,      // Node 1: send only after a correct passcode
  MSG_MODE_AWAY,      // Node 1: send only after a correct passcode
  MSG_DOOR_OPEN,      // Node 2: reed switch opened
  MSG_VIBRATION,      // Node 2: vibration sensor
  MSG_HEARTBEAT       // Node 1 and 2: every 10 minutes
};

struct __attribute__((packed)) Packet {
  uint32_t magic;
  uint8_t  node;
  uint8_t  type;
  uint32_t seq;       // use esp_random() for each new message
};
