#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/joystick.h>

// Ruta por defecto del primer joystick conectado en Linux
#define JOYSTICK_DEV "/dev/input/js0"

int main() {
    int fd;
    struct js_event evento;

    printf("--- Monitor de Joystick PS4 en BeagleBone ---\n");
    printf("Buscando el joystick en %s...\n", JOYSTICK_DEV);

    // Intentamos abrir el archivo del joystick
    fd = open(JOYSTICK_DEV, O_RDONLY);
    if (fd == -1) {
        perror("Error: No se pudo encontrar o abrir el Joystick");
        printf("Asegurate de que esté conectado y de tener permisos (sudo).\n");
        return -1;
    }

    printf("¡Joystick conectado exitosamente!\n");
    printf("Mové los analógicos o presioná botones (Ctrl+C para salir)...\n\n");

    // Bucle infinito leyendo eventos
    while (1) {
        // read() se bloquea automáticamente hasta que el usuario toca algo.
        // Esto es muchísimo más eficiente que el Polling puro.
        ssize_t bytes = read(fd, &evento, sizeof(evento));

        if (bytes == sizeof(evento)) {
            // Limpiamos la bandera de inicialización para ignorar los valores 
            // de configuración inicial que escupe el driver al arrancar.
            evento.type &= ~JS_EVENT_INIT;

            // Procesamos Ejes Analógicos (Palancas y Gatillos L2/R2)
            if (evento.type == JS_EVENT_AXIS) {
                // Los valores analógicos en Linux van de -32767 a +32767
                printf("Analógico movido -> Eje ID: %d | Valor: %6d\n", 
                       evento.number, evento.value);
            }
            // Procesamos Botones Digitales (X, Círculo, Triángulo, Cuadrado, R1, L1, etc.)
            else if (evento.type == JS_EVENT_BUTTON) {
                printf("Botón presionado -> Botón ID: %d | Estado: %s\n", 
                       evento.number, evento.value ? "PRESIONADO (1)" : "SUELTO (0)");
            }
        }
    }

    close(fd);
    return 0;
}