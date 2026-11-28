#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/usb.h>
#include <linux/slab.h>

#define VENDOR_ID 0x0079
#define PRODUCT_ID 0x0006

static struct urb *netmak_urb;
static unsigned char *transfer_buffer;

static const struct usb_device_id netmak_table[] = {
    { USB_DEVICE(VENDOR_ID, PRODUCT_ID) },
    { } 
};
MODULE_DEVICE_TABLE(usb, netmak_table);

// --- MANEJADOR DE INTERRUPCIONES ---
static void netmak_irq(struct urb *urb)
{
    unsigned char *datos = urb->transfer_buffer;
    
    // Variables para el Anti-Spam y Detección de Flancos
    static unsigned char est_ant_b5 = 0;
    static unsigned char est_ant_b6 = 0;
    static int dpad_ant = 15;
    static int ant_lx = 0, ant_ly = 0;
    static int ant_rx = 0, ant_ry = 0;

    // --- 1. LECTURA DE CRUCETA (D-PAD) ---
    int dpad = datos[5] & 0x0F; 
    if (dpad != dpad_ant) {
        switch(dpad) {
            case 0: printk(KERN_INFO "NETMAK DPAD: ARRIBA\n"); break;
            case 1: printk(KERN_INFO "NETMAK DPAD: DIAG ARRIBA-DER\n"); break;
            case 2: printk(KERN_INFO "NETMAK DPAD: DERECHA\n"); break;
            case 3: printk(KERN_INFO "NETMAK DPAD: DIAG ABAJO-DER\n"); break;
            case 4: printk(KERN_INFO "NETMAK DPAD: ABAJO\n"); break;
            case 5: printk(KERN_INFO "NETMAK DPAD: DIAG ABAJO-IZQ\n"); break;
            case 6: printk(KERN_INFO "NETMAK DPAD: IZQUIERDA\n"); break;
            case 7: printk(KERN_INFO "NETMAK DPAD: DIAG ARRIBA-IZQ\n"); break;
            case 15: printk(KERN_INFO "NETMAK DPAD: SUELTO\n"); break;
        }
        dpad_ant = dpad;
    }

    // --- 2. PALANCAS ANALÓGICAS ---
    #define UMBRAL_BAJO 30
    #define UMBRAL_ALTO 225

    // Primero, evaluamos el estado puro de los 4 ejes
    int curr_lx = (datos[0] < UMBRAL_BAJO) ? -1 : (datos[0] > UMBRAL_ALTO) ? 1 : 0;
    int curr_ly = (datos[1] < UMBRAL_BAJO) ? -1 : (datos[1] > UMBRAL_ALTO) ? 1 : 0;
    int curr_rx = (datos[3] < UMBRAL_BAJO) ? -1 : (datos[3] > UMBRAL_ALTO) ? 1 : 0; // datos[3] es X Derecha
    int curr_ry = (datos[2] < UMBRAL_BAJO) ? -1 : (datos[2] > UMBRAL_ALTO) ? 1 : 0; // datos[2] es Y Derecha

    // EL FILTRO ANTI-FANTASMA INDESTRUCTIBLE 
    // Ya no miramos la diferencia de voltaje. Si la palanca izquierda está moviéndose
    // y la palanca derecha adopta EXACTAMENTE el mismo estado (-1 o 1), lo consideramos
    // ruido de hardware y obligamos a la palanca derecha a ignorarlo.
    if (curr_lx != 0 && curr_ry == curr_lx) {
        curr_ry = 0; 
    }

    // Procesamos Palanca Izquierda
    if (curr_lx != ant_lx || curr_ly != ant_ly) {
        if (curr_lx == 0 && curr_ly == 0) printk(KERN_INFO "NETMAK L-STICK: CENTRO\n");
        else printk(KERN_INFO "NETMAK L-STICK: MOVIENDOSE (X:%d Y:%d)\n", curr_lx, curr_ly);
        ant_lx = curr_lx; ant_ly = curr_ly;
    }

    // Procesamos Palanca Derecha
    if (curr_rx != ant_rx || curr_ry != ant_ry) {
        if (curr_rx == 0 && curr_ry == 0) printk(KERN_INFO "NETMAK R-STICK: CENTRO\n");
        else printk(KERN_INFO "NETMAK R-STICK: MOVIENDOSE (X:%d Y:%d)\n", curr_rx, curr_ry);
        ant_rx = curr_rx; ant_ry = curr_ry;
    }

    // --- 3. BOTONES PRINCIPALES ---
    unsigned char cambios_b5 = datos[5] ^ est_ant_b5;
    if (cambios_b5) {
        if (cambios_b5 & 0x10) printk(KERN_INFO "NETMAK Boton 1 (Triangulo): %s\n", (datos[5] & 0x10) ? "PRESIONADO" : "SUELTO");
        if (cambios_b5 & 0x20) printk(KERN_INFO "NETMAK Boton 2 (Circulo): %s\n", (datos[5] & 0x20) ? "PRESIONADO" : "SUELTO");
        if (cambios_b5 & 0x40) printk(KERN_INFO "NETMAK Boton 3 (X): %s\n", (datos[5] & 0x40) ? "PRESIONADO" : "SUELTO");
        if (cambios_b5 & 0x80) printk(KERN_INFO "NETMAK Boton 4 (Cuadrado): %s\n", (datos[5] & 0x80) ? "PRESIONADO" : "SUELTO");
        est_ant_b5 = datos[5];
    }

    // --- 4. GATILLOS Y SISTEMA ---
    unsigned char cambios_b6 = datos[6] ^ est_ant_b6;
    if (cambios_b6) {
        if (cambios_b6 & 0x01) printk(KERN_INFO "NETMAK L1: %s\n", (datos[6] & 0x01) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x02) printk(KERN_INFO "NETMAK R1: %s\n", (datos[6] & 0x02) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x04) printk(KERN_INFO "NETMAK L2: %s\n", (datos[6] & 0x04) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x08) printk(KERN_INFO "NETMAK R2: %s\n", (datos[6] & 0x08) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x10) printk(KERN_INFO "NETMAK SELECT: %s\n", (datos[6] & 0x10) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x20) printk(KERN_INFO "NETMAK START: %s\n", (datos[6] & 0x20) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x40) printk(KERN_INFO "NETMAK L3 (Clic Izq): %s\n", (datos[6] & 0x40) ? "PRESIONADO" : "SUELTO");
        if (cambios_b6 & 0x80) printk(KERN_INFO "NETMAK R3 (Clic Der): %s\n", (datos[6] & 0x80) ? "PRESIONADO" : "SUELTO");
        est_ant_b6 = datos[6];
    }

    usb_submit_urb(urb, GFP_ATOMIC);
}

// --- RESTO DEL DRIVER ---
static int netmak_probe(struct usb_interface *interface, const struct usb_device_id *id)
{
    struct usb_device *device = interface_to_usbdev(interface);
    struct usb_host_interface *iface_desc = interface->cur_altsetting;
    struct usb_endpoint_descriptor *endpoint = &iface_desc->endpoint[0].desc;
    int pipe;

    printk(KERN_INFO "NETMAK: ¡Driver V5 - Filtro Anti-Fantasma Extremo Activado!\n");

    transfer_buffer = kmalloc(8, GFP_KERNEL);
    netmak_urb = usb_alloc_urb(0, GFP_KERNEL);
    pipe = usb_rcvintpipe(device, endpoint->bEndpointAddress);
    usb_fill_int_urb(netmak_urb, device, pipe, transfer_buffer, 8, netmak_irq, NULL, endpoint->bInterval);
    usb_submit_urb(netmak_urb, GFP_KERNEL);

    return 0;
}

static void netmak_disconnect(struct usb_interface *interface)
{
    if (netmak_urb) {
        usb_kill_urb(netmak_urb);
        usb_free_urb(netmak_urb);
    }
    if (transfer_buffer) kfree(transfer_buffer);
    printk(KERN_INFO "NETMAK: Joystick Desconectado.\n");
}

static struct usb_driver netmak_driver = {
    .name       = "netmak_driver",
    .id_table   = netmak_table,
    .probe      = netmak_probe,
    .disconnect = netmak_disconnect,
};

static int __init netmak_init(void) { return usb_register(&netmak_driver); }
static void __exit netmak_exit(void) { usb_deregister(&netmak_driver); }

module_init(netmak_init);
module_exit(netmak_exit);
MODULE_LICENSE("GPL");