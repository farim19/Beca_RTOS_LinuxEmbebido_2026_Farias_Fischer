# --- CONFIGURACIÓN DE COMPILACIÓN ---
CC = arm-linux-gnueabihf-gcc
CFLAGS = -static -Wall
TARGET = SERVCOMUNICACION
SRC = servidor.c

# --- CONFIGURACIÓN DE RED (BEAGLEBONE) ---
# Cambiá esta IP por la que le configuraste al puerto USB
IP_PLACA = 10.0.0.2
USUARIO = debian
DESTINO = /home/debian/

# Regla por defecto: solo compilar
all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET)

# Regla nueva: Compilar Y enviar a la placa
enviar: $(TARGET)
	scp $(TARGET) $(USUARIO)@$(IP_PLACA):$(DESTINO)

# Regla para limpiar archivos viejos
clean:
	rm -f $(TARGET)