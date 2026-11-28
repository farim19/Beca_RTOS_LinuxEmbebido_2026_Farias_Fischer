# --- CONFIGURACIÓN DE COMPILACIÓN ---
CC = arm-linux-gnueabihf-gcc
CFLAGS = -static -Wall -O2
TARGET = mando_ps4_serial
SRC = main.c

# --- CONFIGURACIÓN DE RED (BEAGLEBONE) ---
IP_PLACA = 192.168.6.2
USUARIO = debian
DESTINO = /home/debian/

# Definimos cuáles reglas no son archivos físicos
.PHONY: all enviar test clean

# Regla por defecto: solo compilar
all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET)

# Regla ENVIAR: Mata proceso viejo (si existe), borra archivo, copia y da permisos
enviar: $(TARGET)
	@echo "Limpiando la pista en la BeagleBone..."
	-ssh -t $(USUARIO)@$(IP_PLACA) "sudo killall $(TARGET) 2>/dev/null || true; sudo rm -f $(DESTINO)$(TARGET)"
	@echo "Enviando archivo nuevo por red..."
	scp $(TARGET) $(USUARIO)@$(IP_PLACA):$(DESTINO)
	@echo "Dando permisos de ejecución..."
	ssh $(USUARIO)@$(IP_PLACA) "chmod +x $(DESTINO)$(TARGET)"
	@echo "¡Listo para usarse!"

# Regla TEST: Hace todo lo de "enviar" y además lo ejecuta al instante
test: enviar
	@echo "Iniciando monitor serial en la placa..."
	ssh -t $(USUARIO)@$(IP_PLACA) "sudo $(DESTINO)$(TARGET)"

# Regla para limpiar archivos compilados en tu PC
clean:
	rm -f $(TARGET)