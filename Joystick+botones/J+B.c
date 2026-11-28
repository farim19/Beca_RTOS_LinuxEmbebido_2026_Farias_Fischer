#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>

// Pines mapeados para los 4 botones (P8_11, P8_12, P8_15, P8_16)
int pines_botones[] = {45, 44, 47, 46};
int num_botones = 4;

// Función para inicializar los pines digitales como entrada
void setup_gpio(int gpio) {
    char buffer[256];
    int fd;

    fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd != -1) {
        sprintf(buffer, "%d", gpio);
        write(fd, buffer, strlen(buffer));
        close(fd);
    }

    usleep(100000); // Tiempo para que el Kernel asimile los cambios

    sprintf(buffer, "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(buffer, O_WRONLY);
    if (fd != -1) {
        write(fd, "in", 2);
        close(fd);
    }
}

// Función para leer un botón con lógica invertida (Pull-Up)
int leer_boton(int gpio) {
    char buffer[256];
    char val;
    int fd;

    sprintf(buffer, "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(buffer, O_RDONLY);
    
    if (fd == -1) return 0;
    
    read(fd, &val, 1);
    close(fd);
    
    // Retorna 1 si está presionado (lee GND/'0'), 0 si está suelto
    return (val == '0') ? 1 : 0; 
}

// Función para leer un canal analógico del Joystick
int leer_adc(int canal) {
    FILE *fp;
    char comando[256];
    int valor = 0;

    sprintf(comando, "cat /sys/devices/ocp.3/helper.*/AIN%d 2>/dev/null", canal);
    fp = popen(comando, "r");
    
    if (fp != NULL) {
        fscanf(fp, "%d", &valor);
        pclose(fp);
    }
    
    return valor; // Retorna milivoltios
}

int main() {
    int val_x, val_y;
    int estado_b[4]; // Array para guardar el estado de los 4 botones

    printf("--- Consola de Control: Joystick + 4 Botones ---\n");
    printf("Inicializando hardware...\n");

    // 1. Cargar el driver analógico
    system("sh -c 'echo cape-bone-iio > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    
    // 2. Configurar los 4 pines digitales
    for (int i = 0; i < num_botones; i++) {
        setup_gpio(pines_botones[i]);
    }

    system("sleep 1"); // Pausa de estabilización general

    printf("\n¡Sistema unificado listo!\n");
    printf("Presioná Ctrl+C para detener la ejecución.\n\n");

    while (1) {
        // Leer analógicos
        val_x = leer_adc(0); // AIN0
        val_y = leer_adc(1); // AIN1

        // Leer digitales
        for (int i = 0; i < num_botones; i++) {
            estado_b[i] = leer_boton(pines_botones[i]);
        }

        // Interfaz visual en una sola línea
        // Usamos [X] para presionado y [ ] para suelto
        printf("Eje X: %4d mV | Eje Y: %4d mV | B1[%c] B2[%c] B3[%c] B4[%c]   \r", 
                val_x, 
                val_y, 
                estado_b[0] ? 'X' : ' ',
                estado_b[1] ? 'X' : ' ',
                estado_b[2] ? 'X' : ' ',
                estado_b[3] ? 'X' : ' ');
        
        fflush(stdout);
        
        // Frecuencia de muestreo de aprox 20 Hz (50 ms)
        usleep(50000); 
    }

    return 0;
}