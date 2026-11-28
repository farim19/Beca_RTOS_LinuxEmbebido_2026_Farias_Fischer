#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Definimos las rutas del sistema para el GPIO 20
#define GPIO_PATH "/sys/class/gpio"
#define GPIO_PIN "20"

// Función auxiliar para simplificar la escritura en los archivos del sistema
void escribir_archivo(char *ruta, char *valor) {
    FILE *archivo = fopen(ruta, "w");
    if (archivo == NULL) {
        printf("Error: No se pudo abrir %s. ¿Ejecutaste con sudo?\n", ruta);
        exit(1);
    }
    fprintf(archivo, "%s", valor);
    fclose(archivo);
}

int main() {
    char ruta[100];
    char comando[20];

    printf("--- Control de LED Externo (GPIO 20 / P9_41) ---\n");

    // 1. Exportar el pin (Decirle a Linux que queremos usar el GPIO 20)
    sprintf(ruta, "%s/export", GPIO_PATH);
    // Ruta == /sys/class/gpio/export
    FILE *export_file = fopen(ruta, "w");
    if (export_file != NULL) {
        fprintf(export_file, "%s", GPIO_PIN);
        fclose(export_file);
        // Le damos 100ms a Linux para que cree la carpeta /sys/class/gpio/gpio20
        usleep(100000); 
    }

    // 2. Configurar el pin como salida (direction = "out")
    sprintf(ruta, "%s/gpio%s/direction", GPIO_PATH, GPIO_PIN);
    // Ruta == /sys/class/gpio/gpio20/direction
    escribir_archivo(ruta, "out");

    // Preparamos la ruta del archivo "value" para el bucle
    sprintf(ruta, "%s/gpio%s/value", GPIO_PATH, GPIO_PIN);
     // Ruta == /sys/class/gpio/gpio20/value
    printf("Sistema listo. Escribí 'on', 'off' o 'salir'.\n\n");

    // 3. Bucle interactivo pidiendo texto al usuario
    while(1) {
        printf("Comando> ");
        scanf("%19s", comando); // Leemos lo que se escribe en la terminal

        if (strcmp(comando, "on") == 0) {
            escribir_archivo(ruta, "1"); // Escribimos un "1" lógico (3.3V)
            printf(" -> LED Encendido\n");
            
        } else if (strcmp(comando, "off") == 0) {
            escribir_archivo(ruta, "0"); // Escribimos un "0" lógico (0V)
            printf(" -> LED Apagado\n");
            
        } else if (strcmp(comando, "salir") == 0) {
            printf("Cerrando programa y liberando pin...\n");
            break; // Rompemos el bucle
            
        } else {
            printf(" -> Error: Comando no reconocido.\n");
        }
    }

    // 4. Liberar el pin (Unexport) para dejar el sistema limpio
    sprintf(ruta, "%s/unexport", GPIO_PATH);
    FILE *unexport_file = fopen(ruta, "w");
    if (unexport_file != NULL) {
        fprintf(unexport_file, "%s", GPIO_PIN);
        fclose(unexport_file);
    }

    return 0;
}