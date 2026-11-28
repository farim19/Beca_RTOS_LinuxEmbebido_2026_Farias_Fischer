#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

int main() {
    // IMPORTANTE: Cambiá hidraw0 si tu joystick toma otro número al conectarlo
    int fd = open("/dev/hidraw0", O_RDONLY);
    unsigned char datos[8];

    if (fd < 0) {
        perror("Error abriendo el puerto (¿Te olvidaste de sudo o del número correcto?)");
        return 1;
    }

    printf("--- Monitor de Ejes Analógicos ---\n");
    while (1) {
        if (read(fd, datos, 8) > 0) {
            // Imprime los primeros 4 bytes en formato decimal (0 a 255)
            // El \r hace que se sobreescriba la misma línea para que sea fácil de leer
            printf("B0: %3d | B1: %3d | B2: %3d | B3: %3d\r", 
                   datos[0], datos[1], datos[2], datos[3]);
            fflush(stdout);
        }
    }
    return 0;
}