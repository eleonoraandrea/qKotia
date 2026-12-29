#ifndef BITCOIN_CHAINPARAMSSEEDS_H
#define BITCOIN_CHAINPARAMSSEEDS_H
/**
 * List of fixed seed nodes for the kotia network
 *
 * Each line contains a BIP155 serialized (networkID, addr, port) tuple.
 */
static const uint8_t chainparams_seed_main[] = {
    0x01,0x04,0x5e,0x9c,0x90,0xb2,0xb4,0x5e, // node1.kotia.cash (94.156.144.178:46174)
    0x01,0x04,0xac,0x43,0x90,0xfa,0xb4,0x5e, // node2.kotia.cash (172.67.144.250:46174)
    0x01,0x04,0x68,0x15,0x5f,0x84,0xb4,0x5e, // node2.kotia.cash (104.21.95.132:46174)
};
#endif // BITCOIN_CHAINPARAMSSEEDS_H
