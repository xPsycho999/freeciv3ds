#ifndef NET_UDS_H
#define NET_UDS_H

// Constants for the 3DS local wireless (nwm::UDS) backend.
// Game code uses net_link.h only; net_uds.c implements net_local_host_open(),
// net_local_join(), and net_local_search_open().

#define FC3DS_UDS_WLANCOMM_ID   0x46433344u // "FC3D"
#define FC3DS_UDS_ID8           0x01u
#define FC3DS_UDS_CHANNEL       1u          // non-zero data_channel for udsBind/udsSendTo
#define FC3DS_UDS_APPDATA_MAGIC "FC3DSUDS"

// Shared memory must be 0x1000-byte aligned and large enough for the receive buffer.
#define FC3DS_UDS_RECVBUFSIZE   0x10000u
#define FC3DS_UDS_SHAREDMEM     0x14000u
#define FC3DS_UDS_SCANBUF_SIZE  0x4000u

#endif // NET_UDS_H
