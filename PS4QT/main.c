#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <termios.h>
#include <linux/joystick.h>

#define JOYSTICK_DEV "/dev/input/js0"
// Este es el puerto serie que la BeagleBone crea hacia la PC por el cable USB
#define PUERTO_SERIE "/dev/ttyGS0" 

// Función para configurar el puerto serie
int setup_serial(const char* puerto) {
    int fd = open(puerto, O_RDWR | O_NOCTTY | O_NDELAY);
    if (fd == -1) return -1;
    
    struct termios opciones;
    tcgetattr(fd, &opciones);
    
    cfsetispeed(&opciones, B115200);
    cfsetospeed(&opciones, B115200);
    
    opciones.c_cflag |= (CLOCAL | CREAD | CS8);
    opciones.c_cflag &= ~(PARENB | CSTOPB | CSIZE);
    opciones.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
    opciones.c_oflag &= ~OPOST;
    
    tcsetattr(fd, TCSANOW, &opciones);
    return fd;
}

int main() {
    int fd_js, fd_serial;
    struct js_event evento;
    char paquete[64];

    // Abrimos el puerto serie para enviar a Qt
    fd_serial = setup_serial(PUERTO_SERIE);
    if (fd_serial == -1) {
        perror("Error abriendo el puerto serie USB de la placa");
        return -1;
    }

    // Abrimos el Joystick
    fd_js = open(JOYSTICK_DEV, O_RDONLY);
    if (fd_js == -1) {
        perror("Error: No se pudo encontrar el Joystick de PS4");
        return -1;
    }

    // Bucle infinito leyendo eventos y enviándolos empaquetados
    while (1) {
        ssize_t bytes = read(fd_js, &evento, sizeof(evento));

        if (bytes == sizeof(evento)) {
            evento.type &= ~JS_EVENT_INIT;

            // Si es un Analógico (A)
            if (evento.type == JS_EVENT_AXIS) {
                sprintf(paquete, "A,%d,%d\n", evento.number, evento.value);
                write(fd_serial, paquete, strlen(paquete));
            }
            // Si es un Botón Digital (B)
            else if (evento.type == JS_EVENT_BUTTON) {
                sprintf(paquete, "B,%d,%d\n", evento.number, evento.value);
                write(fd_serial, paquete, strlen(paquete));
            }
        }
    }

    close(fd_js);
    close(fd_serial);
    return 0;
}