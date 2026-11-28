#include <stdio.h>
#include <sys/ipc.h>
#include <sys/shm.h>

int main() {
    // 1. Usar exactamente la misma llave que el escritor
    key_t clave = ftok("/tmp", 65);
    
    // 2. Buscar el bloque de memoria existente (Sin IPC_CREAT)
    int shmid = shmget(clave, 5 * sizeof(int), 0666);
    
    // 3. Enganchar nuestro puntero al mismo bloque físico de RAM
    int *array_compartido = (int*) shmat(shmid, (void*)0, 0);

    printf("--- PROGRAMA LECTOR (SHM) ---\n");
    printf("Leyendo el array directamente desde la RAM:\n");
    
    // 4. Imprimir los datos
    for (int i = 0; i < 5; i++) {
        printf("Array[%d] = %d\n", i, array_compartido[i]);
    }

    // 5. Desenganchar y finalmente DESTRUIR (IPC_RMID) el bloque del sistema
    shmdt(array_compartido);
    shmctl(shmid, IPC_RMID, NULL);
    
    printf("\nLectura finalizada y memoria liberada del sistema.\n");
    return 0;
}