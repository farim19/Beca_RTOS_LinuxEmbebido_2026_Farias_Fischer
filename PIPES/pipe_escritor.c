#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

int main() {
    char *ruta_pipe = "/tmp/tp4_pipe";
    int num;

    // 1. Crear la tubería FIFO (Si ya existe, no hace nada)
    mkfifo(ruta_pipe, 0666);

    printf("--- PROGRAMA ESCRITOR (PIPES) ---\n");
    printf("Esperando a que se conecte el lector...\n");
    
    // 2. Abrir el tubo en modo Solo Escritura (se bloquea hasta que el lector también lo abra)
    int fd = open(ruta_pipe, O_WRONLY);

    printf("¡Lector conectado! Ingresá números enteros (0 para terminar e imprimir suma):\n");
    
    // 3. Bucle para escribir números en la tubería
    while (1) {
        printf("> ");
        scanf("%d", &num);
        
        write(fd, &num, sizeof(num)); // Enviamos los 4 bytes del entero crudo
        
        if (num == 0) break; // Condición de salida
    }

    close(fd);
    return 0;
}