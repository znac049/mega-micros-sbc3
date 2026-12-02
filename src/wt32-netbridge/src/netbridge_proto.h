/*
 * netbridge serial protocol - shared by the WT32-ETH01 firmware and the
 * Mega-DOS programs that talk to it (src/diskimages/src/wget).
 *
 * There are two copies of this file, one in each tree. Keep them identical.
 * See PROTOCOL.md for the full description.
 */
#pragma once

#define NB_PROTO_VERSION    1

/* Control bytes */
#define NB_SOH      0x01    /* start of frame (bridge -> host) */
#define NB_ACK      0x06    /* host -> bridge, followed by the frame's seq */
#define NB_NAK      0x15    /* host -> bridge: send that frame again */
#define NB_CAN      0x18    /* host -> bridge: abandon the request */

/* Requests (host -> bridge) are text lines: '#' <verb> [' ' <arg>] '\r' */
#define NB_REQ_START    '#'
#define NB_MAX_REQUEST  1024    /* longest request line, without '#' and '\r' */

/* Frame types (bridge -> host) */
#define NB_F_HEADER 'H'     /* status(2) length(4, 0xFFFFFFFF = unknown) */
#define NB_F_DATA   'D'     /* 1..NB_MAX_PAYLOAD bytes of the body */
#define NB_F_END    'E'     /* total body bytes sent (4) */
#define NB_F_ERROR  'X'     /* ASCII message; ends the request */
#define NB_F_INFO   'I'     /* ASCII text; ends the request */

#define NB_MAX_PAYLOAD  1024
#define NB_UNKNOWN_LEN  0xFFFFFFFFu

/*
 * Frame layout:
 *   SOH type seq len_hi len_lo payload[len] crc_hi crc_lo
 * The CRC is CRC-16/XMODEM (poly 0x1021, init 0) over type..payload.
 */
#define NB_FRAME_OVERHEAD   7
