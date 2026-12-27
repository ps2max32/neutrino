#include "ministack_udp.h"
#include "smap.h"

#include <stdio.h>


void udp_packet_init(udp_packet_t *pkt, uint32_t ip_dst, uint16_t port_dst)
{
    ip_packet_init((ip_packet_t *)pkt, ip_dst);

    //pkt->udp.port_src = ;
    pkt->udp.port_dst = htons(port_dst);
    //pkt->udp.len      = ;
    //pkt->udp.csum     = ;
}

#define UDP_MAX_PORTS 4
static udp_socket_t udp_ports[UDP_MAX_PORTS];
udp_socket_t *udp_bind(uint16_t port_src, udp_port_handler handler, void *handler_arg)
{
    int i;

    for (i=0; i<UDP_MAX_PORTS; i++) {
        if (udp_ports[i].port_src == 0) {
            udp_ports[i].port_src    = port_src;
            udp_ports[i].handler     = handler;
            udp_ports[i].handler_arg = handler_arg;
            /* Online play: datagrams for this port are the loader's, also where the game uses the same address. */
            smap_reserve_host_udp_port(port_src);
            return &udp_ports[i];
        }
    }

    return NULL;
}

int udp_packet_send_ll(udp_socket_t *socket, udp_packet_t *pkt, uint16_t pktdatasize, const void *data, uint16_t datasize)
{
    pkt->udp.port_src = htons(socket->port_src);
    pkt->udp.len  = htons(sizeof(udp_header_t) + pktdatasize + datasize);
    pkt->udp.csum = 0; // not needed

    return ip_packet_send_ll((ip_packet_t *)pkt, sizeof(udp_header_t) + pktdatasize, data, datasize);
}

int handle_rx_udp(const uint8_t *hdr, uint16_t hdr_len)
{
    const udp_packet_t *pkt = (const udp_packet_t *)hdr;
    uint16_t dport;
    int i;

    dport = ntohs(pkt->udp.port_dst);

    for (i=0; i<UDP_MAX_PORTS; i++) {
        /* A free slot has port 0 and no handler */
        if (udp_ports[i].handler != NULL && dport == udp_ports[i].port_src)
            return udp_ports[i].handler(&udp_ports[i], udp_ports[i].handler_arg, hdr, hdr_len);
    }

    //M_DEBUG("ministack: udp: dport 0x%X\n", dport);
    return -1;
}
