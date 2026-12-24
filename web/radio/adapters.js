// Los adaptadores RTL8812BU que la pagina pide y el worker abre: los de kUsbAliases (wifi-sdr src/session.h, con el
// Linksys de cmake/kepyur_patches.cmake)
export const ADAPTERS = [
  {vendorId: 0x0bda, productId: 0xb812},  // Realtek
  {vendorId: 0x2357, productId: 0x0115},  // TP-Link Archer T4U v3
  {vendorId: 0x2357, productId: 0x012d},  // TP-Link Archer T3U
  {vendorId: 0x2357, productId: 0x0138},  // TP-Link Archer T3U Plus
  {vendorId: 0x13b1, productId: 0x0045},  // Linksys WUSB6300 V2
];
export const isAdapter = (d) => ADAPTERS.some((a) => a.vendorId === d.vendorId && a.productId === d.productId);
