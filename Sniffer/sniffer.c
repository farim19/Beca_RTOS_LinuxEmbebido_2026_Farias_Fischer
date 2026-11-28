#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>

// CAMBIÁ ESTE NÚMERO POR EL QUE TE DIO EL PASO 1 (ej: /dev/hidraw1)
#define DISPOSITIVO_RAW "/dev/hidraw0" 

int main() {
    int fd;
    // Los joysticks genéricos suelen mandar paquetes de 8 bytes
    unsigned char paquete[8]; 

    printf("--- Sniffer de USB HID (Ingeniería Inversa) ---\n");
    printf("Escuchando a %s...\n\n", DISPOSITIVO_RAW);

    fd = open(DISPOSITIVO_RAW, O_RDONLY);
    if (fd < 0) {
        perror("Error al abrir el dispositivo (¿Te olvidaste del sudo?)");
        return 1;
    }

    printf("¡Conectado! Movimientos en vivo (Hexadecimal):\n");
    printf("B0 B1 B2 B3 B4 B5 B6 B7\n");
    printf("-----------------------\n");

    while (1) {
        // Leemos el paquete crudo del USB
        ssize_t bytes = read(fd, paquete, sizeof(paquete));
        
        if (bytes > 0) {
            // Imprimimos cada byte en formato Hexadecimal (00 a FF)
            for (int i = 0; i < bytes; i++) {
                printf("%02X ", paquete[i]);
            }
            printf("\r"); // Volvemos al inicio de la línea para no hacer spam
            fflush(stdout); // Forzamos la actualización de la pantalla
        }
    }

    close(fd);
    return 0;
}