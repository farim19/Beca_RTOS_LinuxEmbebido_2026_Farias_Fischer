#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>

// Los números internos de Linux para P8_11, P8_12, P8_15 y P8_16
int gpios[] = {45, 44, 47, 46};
int num_botones = 4;

// Función para inicializar los puertos como entrada
void setup_gpio(int gpio) {
    char buffer[256];
    int fd;

    // 1. Exportar el pin (Encenderlo en el SO)
    fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd != -1) {
        sprintf(buffer, "%d", gpio);
        write(fd, buffer, strlen(buffer));
        close(fd);
    }

    // Le damos tiempo al Kernel viejo para crear las carpetas
    usleep(100000);

    // 2. Configurar la dirección como "in" (Entrada)
    sprintf(buffer, "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(buffer, O_WRONLY);
    if (fd != -1) {
        write(fd, "in", 2);
        close(fd);
    }
}

// Función para leer el estado físico del pin
int leer_boton(int gpio) {
    char buffer[256];
    char val;
    int fd;

    sprintf(buffer, "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(buffer, O_RDONLY);
    
    if (fd == -1) return 0;
    
    read(fd, &val, 1);
    close(fd);
    
    // LÓGICA INVERTIDA: Si lee '0' (GND), significa que está presionado.
    if (val == '0') {
        return 1; // Retorna 1 (Verdadero) indicando que hay pulsación
    } else {
        return 0; // Retorna 0 (Falso) indicando que está suelto
    }
}

int main() {
    // Arrays para guardar el estado y no spamear la consola
    int estado_anterior[4] = {0, 0, 0, 0};
    int estado_actual;

    printf("--- Lector de 4 Botones (Pull-Up) ---\n");
    printf("Configurando hardware...\n");

    for (int i = 0; i < num_botones; i++) {
        setup_gpio(gpios[i]);
    }

    printf("¡Hardware listo! Esperando pulsaciones...\n");
    printf("Presioná Ctrl+C para salir.\n\n");

    // Bucle infinito de sondeo (Polling)
    while (1) {
        for (int i = 0; i < num_botones; i++) {
            estado_actual = leer_boton(gpios[i]);

            // Detección de flanco de bajada: Solo avisa si ahora está apretado y antes no lo estaba
            if (estado_actual == 1 && estado_anterior[i] == 0) {
                printf(" -> ¡Botón %d presionado! (Pin GPIO %d)\n", i + 1, gpios[i]);
            }

            // Actualizamos la memoria para la próxima vuelta
            estado_anterior[i] = estado_actual;
        }
        
        // Un freno de 10 milisegundos para no saturar al procesador leyendo archivos sin parar
        usleep(10000); 
    }

    return 0;
}