#include <stdio.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <unistd.h>

int main() {
    // 1. Crear una "llave" única en el sistema
    key_t clave = ftok("/tmp", 65);
    
    // 2. Pedirle a Linux un bloque de memoria del tamaño de 5 enteros (IPC_CREAT lo crea)
    int shmid = shmget(clave, 5 * sizeof(int), 0666 | IPC_CREAT);
    
    // 3. Attach (Enganchar) ese bloque de memoria física al puntero de nuestro programa
    int *array_compartido = (int*) shmat(shmid, (void*)0, 0);

    printf("--- PROGRAMA ESCRITOR (SHM) ---\n");
    printf("Llenando el array en la RAM compartida...\n");
    
    // 4. Llenar el array
    for (int i = 0; i < 5; i++) {
        array_compartido[i] = (i + 1) * 10; // Cargamos 10, 20, 30, 40, 50
        printf("Posición %d cargada con: %d\n", i, array_compartido[i]);
    }
    
    // 5. Detach (Desenganchar) el puntero para proteger la memoria, pero NO la destruimos
    shmdt(array_compartido);
    printf("\nArray en memoria. Podés cerrar esto y ejecutar el lector.\n");
    
    return 0;
}