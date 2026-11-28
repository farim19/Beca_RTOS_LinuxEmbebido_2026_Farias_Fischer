#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int main() {
    char *ruta_pipe = "/tmp/tp4_pipe";
    int num;
    int suma = 0;

    printf("--- PROGRAMA LECTOR (PIPES) ---\n");
    printf("Abriendo tubería...\n");
    
    // 1. Abrir la tubería en modo Solo Lectura
    int fd = open(ruta_pipe, O_RDONLY);

    // 2. Leer continuamente hasta que llegue un 0
    while (1) {
        read(fd, &num, sizeof(num)); // Extraer los 4 bytes
        
        if (num == 0) break;
        
        suma += num;
        printf("Recibido: %d | Suma parcial: %d\n", num, suma);
    }

    printf("\nSuma total final: %d\n", suma);
    close(fd);
    return 0;
}