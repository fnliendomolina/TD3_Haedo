
#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <ctype.h>
#include <math.h>
#include <dirent.h>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <time.h>

#define PORT 5000
#define UDP_PORT 5001
#define BACKLOG 30
#define BUFFER_SIZE 256
#define ID_SIZE 32

#define FLAG_MAX_TEMP 28
#define LOG_DIR "registros"
#define LAST_DIR "ultimas"

int flagTemperatura = 0; //indica si la temp supera los 45 grados

// --------------------------------------------------
// SIGCHLD
// --------------------------------------------------

void sigchld_handler(int signo)
{
    (void)signo;

    int saved_errno = errno;

    while (waitpid(-1, NULL, WNOHANG) > 0);

    errno = saved_errno;
}

// --------------------------------------------------
// OBTENER FECHA Y HORA PARA GUARDAR EN ARCHIVO
// --------------------------------------------------

void obtener_fecha_hora(char *buffer, size_t tam)
{
    time_t ahora = time(NULL);
    struct tm tiempo_local;

    localtime_r(&ahora, &tiempo_local);

    strftime(buffer, tam, "%Y-%m-%d %H:%M:%S", &tiempo_local);
}

// --------------------------------------------------
// ENVIAR DATOS
// --------------------------------------------------

int send_all(int fd, const char *data)
{
    size_t len = strlen(data);
    size_t total = 0;

    while (total < len)
    {
        ssize_t n = send(fd, data + total,
                         len - total, MSG_NOSIGNAL);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return -1;
        }

        total += n;
    }

    return 0;
}

// --------------------------------------------------
// RECIBIR UNA LINEA
// --------------------------------------------------

int read_line(int fd, char *buffer, size_t size)
{
    size_t pos = 0;
    int overflow = 0;

    while (1)
    {
        char c;

        ssize_t n = recv(fd, &c, 1, 0);

        if (n == 0)
            return pos == 0 && !overflow ? 0 :
                   overflow ? -2 : (int)pos;

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return -1;
        }

        if (c == '\n')
            break;

        if (c == '\r')
            continue;

        if (pos < size - 1)
            buffer[pos++] = c;
        else
            overflow = 1;
    }

    buffer[pos] = '\0';

    return overflow ? -2 : (int)pos;
}

// --------------------------------------------------
// VALIDAR ID
// --------------------------------------------------

int validar_id(const char *id)
{
    if (!id[0])
        return 0;

    for (int i = 0; id[i]; i++)
    {
        if (!isalnum((unsigned char)id[i]) &&
            id[i] != '_' && id[i] != '-')
            return 0;
    }

    return 1;
}

// --------------------------------------------------
// GUARDAR HISTORIAL
// --------------------------------------------------

void guardar_historial(const char *id, const char *trama)
{
    char path[256];
    char fecha[32];
    char registro[512];

    obtener_fecha_hora(fecha, sizeof(fecha));

    snprintf(registro, sizeof(registro),
             "%s;%s\n",trama,fecha);

    snprintf(path, sizeof(path),
             "%s/%s.txt", LOG_DIR, id);

    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);

    if (fd < 0)
    {
        perror("open historial");
        return;
    }

    flock(fd, LOCK_EX);

    write(fd, registro, strlen(registro));

    flock(fd, LOCK_UN);
    close(fd);
}

// --------------------------------------------------
// ACTUALIZAR ULTIMA MEDICION
// --------------------------------------------------

void actualizar_ultima(const char *id, const char *trama)
{
    char path[256];
    char fecha[32];
    char registro[512];

    obtener_fecha_hora(fecha, sizeof(fecha));

    snprintf(registro, sizeof(registro),
             "%s;%s\n",trama,fecha);

    snprintf(path, sizeof(path),
             "%s/%s.last", LAST_DIR, id);

    printf("[DEBUG] Actualizando archivo: %s\n", path);

    int fd = open(path, O_WRONLY | O_CREAT, 0644);

    if (fd < 0)
    {
        perror("[ERROR] No se pudo abrir el archivo");
        return;
    }

    if (flock(fd, LOCK_EX) < 0)
    {
        perror("[ERROR] flock");
        close(fd);
        return;
    }

    ftruncate(fd, 0);
    lseek(fd, 0, SEEK_SET);

    write(fd, registro, strlen(registro));

    flock(fd, LOCK_UN);
    close(fd);
}

// --------------------------------------------------
// OBTENER ULTIMA MEDICION
// --------------------------------------------------

int obtener_ultima(const char *id, char *buffer, size_t size)
{
    char path[128];

    snprintf(path, sizeof(path),
             LAST_DIR "/%s.last", id);

    int fd = open(path, O_RDONLY);

    if (fd < 0)
        return -1;

    if (flock(fd, LOCK_SH) < 0)
    {
        close(fd);
        return -1;
    }

    ssize_t n = read(fd, buffer, size - 1);

    if (n >= 0)
        buffer[n] = '\0';

    flock(fd, LOCK_UN);
    close(fd);

    return n < 0 ? -1 : (int)n;
}

// --------------------------------------------------
// PROCESAR TRAMA DEL SENSOR
// --------------------------------------------------

void procesar_sensor(char *mensaje, int client_fd)
{
    char id[ID_SIZE];
    float temperatura, humedad;
    char extra;

    int campos = sscanf(mensaje,
        "ID=%31[^;];TEMP=%f;HUM=%f%c",
        id, &temperatura, &humedad, &extra);

    if (campos != 3 || !validar_id(id))
    {
        send_all(client_fd, "ERROR:FORMATO\n");
        return;
    }

    if (!isfinite(temperatura) || !isfinite(humedad) ||
        temperatura < -40 || temperatura > 80 ||
        humedad < 0 || humedad > 100)
    {
        send_all(client_fd, "ERROR:VALORES\n");
        return;
    }

    guardar_historial(id, mensaje);
    actualizar_ultima(id, mensaje);

    printf("[SENSOR] %s | TEMP: %.1f | HUM: %.1f\n",
           id, temperatura, humedad);

    char respuesta[64];

    snprintf(respuesta, sizeof(respuesta),
             "OK:%s\n", id);

    send_all(client_fd, respuesta);
}

void procesar_medicion_udp(char *trama)
{
    char id[32];
    float temperatura;
    float humedad;
    int consumidos = 0;

    // Eliminar salto de linea
    trama[strcspn(trama, "\r\n")] = '\0';

    // Validar formato de la trama
    int resultado = sscanf(
        trama,
        "ID=%31[^;];TEMP=%f;HUM=%f %n",
        id,
        &temperatura,
        &humedad,
        &consumidos
    );

    if (resultado != 3 || trama[consumidos] != '\0')
    {
        printf("[UDP] Trama invalida: %s\n", trama);
        return;
    }

    if (!validar_id(id) ||
        !isfinite(temperatura) ||
        !isfinite(humedad) ||
        temperatura < -40 || temperatura > 80 ||
        humedad < 0 || humedad > 100)
    {
        printf("[UDP] Datos fuera de rango o ID invalido\n");
        return;
    }

    if (!validar_id(id) ||
        temperatura > FLAG_MAX_TEMP)
    {
        flagTemperatura = 1;
    }
    else {
        flagTemperatura = 0;
    }

    printf("[UDP] Sensor: %s | Temp: %.1f | Hum: %.1f\n",
           id, temperatura, humedad);

    guardar_historial(id, trama);
    actualizar_ultima(id, trama);
}

void receptor_udp()
{
    int udp_fd;
    struct sockaddr_in server_addr;
    struct sockaddr_in client_addr;

    char buffer[512];

    socklen_t client_len = sizeof(client_addr);

    udp_fd = socket(AF_INET, SOCK_DGRAM, 0);

    if (udp_fd < 0)
    {
        perror("socket UDP");
        return;
    }

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(UDP_PORT);

    if (bind(udp_fd, (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0)
    {
        perror("bind UDP");
        close(udp_fd);
        return;
    }

    printf("[UDP] Servidor escuchando en puerto %d\n", UDP_PORT);

    while (1)
    {
        ssize_t n = recvfrom(
            udp_fd,
            buffer,
            sizeof(buffer) - 1,
            0,
            (struct sockaddr *)&client_addr,
            &client_len
        );

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            perror("recvfrom");
            continue;
        }

        buffer[n] = '\0';

        printf("[UDP] Mensaje recibido desde %s:%d\n",
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));

        procesar_medicion_udp(buffer);

        // Confirmacion opcional al ESP32
        char *respuesta = "OK";

        if (flagTemperatura) {
            respuesta = "PIN_ON";
        }

        sendto(
            udp_fd,
            respuesta,
            strlen(respuesta),
            0,
            (struct sockaddr *)&client_addr,
            client_len
        );
        printf("[UDP] Comando enviado al ESP32: %s\n", respuesta);
    }

    close(udp_fd);
    return;
}

// --------------------------------------------------
// LISTAR SENSORES
// --------------------------------------------------

void listar_sensores(int client_fd)
{
    DIR *dir = opendir(LAST_DIR);

    if (!dir)
    {
        send_all(client_fd, "ERROR:DIRECTORIO\nEND\n");
        return;
    }

    struct dirent *entry;

    while ((entry = readdir(dir)) != NULL)
    {
        size_t len = strlen(entry->d_name);

        if (len > 5 &&
            strcmp(entry->d_name + len - 5, ".last") == 0)
        {
            char id[ID_SIZE];

            size_t id_len = len - 5;

            if (id_len >= sizeof(id))
                continue;

            memcpy(id, entry->d_name, id_len);
            id[id_len] = '\0';

            if (!validar_id(id))
                continue;

            char linea[64];

            snprintf(linea, sizeof(linea), "%s\n", id);

            if (send_all(client_fd, linea) < 0)
                break;
        }
    }

    closedir(dir);

    send_all(client_fd, "END\n");
}

// --------------------------------------------------
// CONSULTAR UN SENSOR
// --------------------------------------------------

void consultar_sensor(int client_fd, const char *id)
{
    if (!validar_id(id))
    {
        send_all(client_fd, "ERROR:ID\nEND\n");
        return;
    }

    char buffer[BUFFER_SIZE];

    int n = obtener_ultima(id, buffer, sizeof(buffer));

    if (n <= 0)
    {
        send_all(client_fd, "ERROR:SENSOR_NO_DISPONIBLE\nEND\n");
        return;
    }

    // Eliminar saltos de linea almacenados
    buffer[strcspn(buffer, "\r\n")] = '\0';

    send_all(client_fd, buffer);
    send_all(client_fd, "\nEND\n");
}

// --------------------------------------------------
// CONSULTAR TODOS LOS SENSORES
// --------------------------------------------------

void consultar_todos(int client_fd)
{
    DIR *dir = opendir(LAST_DIR);

    if (!dir)
    {
        send_all(client_fd, "ERROR:DIRECTORIO\nEND\n");
        return;
    }

    struct dirent *entry;
    char buffer[BUFFER_SIZE];

    while ((entry = readdir(dir)) != NULL)
    {
        size_t len = strlen(entry->d_name);

        if (len <= 5 ||
            strcmp(entry->d_name + len - 5, ".last") != 0)
            continue;

        char id[ID_SIZE];

        size_t id_len = len - 5;

        if (id_len >= sizeof(id))
            continue;

        memcpy(id, entry->d_name, id_len);
        id[id_len] = '\0';

        if (!validar_id(id))
            continue;

        int n = obtener_ultima(id, buffer, sizeof(buffer));

        if (n > 0)
        {
            buffer[strcspn(buffer, "\r\n")] = '\0';

            if (send_all(client_fd, buffer) < 0 ||
                send_all(client_fd, "\n") < 0)
                break;
        }
    }

    closedir(dir);

    send_all(client_fd, "END\n");
}

// --------------------------------------------------
// PROCESAR COMANDOS
// --------------------------------------------------

int procesar_comando(int client_fd, char *comando)
{
    char id[ID_SIZE];
    char extra;

    if (strcmp(comando, "LIST") == 0)
    {
        listar_sensores(client_fd);
    }
    else if (strcmp(comando, "GET_ALL") == 0)
    {
        consultar_todos(client_fd);
    }
    else if (sscanf(comando, "GET %31s %c", id, &extra) == 1 &&
             strncmp(comando, "GET ", 4) == 0)
    {
        consultar_sensor(client_fd, id);
    }
    else if (strcmp(comando, "HELP") == 0)
    {
        send_all(client_fd,
            "LIST - Listar sensores\n"
            "GET ID - Consultar sensor\n"
            "GET_ALL - Consultar todos\n"
            "HELP - Mostrar comandos\n"
            "QUIT - Desconectar\n"
            "END\n");
    }
    else if (strcmp(comando, "QUIT") == 0)
    {
        send_all(client_fd, "BYE\nEND\n");
        return 0;
    }
    else
    {
        send_all(client_fd, "ERROR:COMANDO\nEND\n");
    }

    return 1;
}

// --------------------------------------------------
// VALIDAR USUARIO
// --------------------------------------------------

int validar_usuario(const char *usuario, const char *password)
{
    FILE *archivo = fopen("usuarios.txt", "r");

    if (archivo == NULL)
    {
        perror("No se pudo abrir usuarios.txt");
        return 0;
    }

    char linea[256];
    int valido = 0;

    while (fgets(linea, sizeof(linea), archivo))
    {
        linea[strcspn(linea, "\r\n")] = '\0';

        char *separador = strchr(linea, ':');

        if (separador == NULL)
            continue;

        *separador = '\0';

        char *user_archivo = linea;
        char *pass_archivo = separador + 1;

        if (strcmp(usuario, user_archivo) == 0 &&
            strcmp(password, pass_archivo) == 0)
        {
            valido = 1;
            break;
        }
    }

    fclose(archivo);
    return valido;
}

// --------------------------------------------------
// ATENDER CLIENTE
// --------------------------------------------------

void atender_cliente(int client_fd)
{
    char linea[512];
    char usuario[32];
    char password[64];
    char extra;

    int n = read_line(client_fd, linea, sizeof(linea));

    if (n <= 0)
        return;

    /*
     * Si el primer mensaje comienza con ID=,
     * se trata de un ESP32.
     */
    if (strncmp(linea, "ID=", 3) == 0)
    {
        do
        {
            procesar_sensor(linea, client_fd);

            n = read_line(client_fd, linea, sizeof(linea));

        } while (n > 0 && strncmp(linea, "ID=", 3) == 0);

        return;
    }

    /*
     * Si no es un sensor, se exige autenticación.
     * Formato: AUTH usuario contraseña
     */
    if (sscanf(linea, "AUTH %31s %63s %c",
               usuario, password, &extra) != 2)
    {
        send_all(client_fd,
                 "ERROR: Debe autenticarse primero\n");
        return;
    }

    if (!validar_usuario(usuario, password))
    {
        send_all(client_fd,
                 "ERROR: Usuario o contraseña incorrectos\n");
        return;
    }

    send_all(client_fd,
             "OK AUTH\n");

    printf("[AUTH] Usuario conectado: %s\n", usuario);

    /*
     * A partir de aquí el cliente está autenticado.
     * Puede ejecutar comandos.
     */
    while ((n = read_line(client_fd, linea, sizeof(linea))) > 0)
    {
        if (strcmp(linea, "QUIT") == 0)
        {
            send_all(client_fd, "BYE\n");
            break;
        }

        procesar_comando(client_fd, linea);
    }

    printf("[AUTH] Usuario desconectado: %s\n", usuario);
}

// --------------------------------------------------
// MAIN
// --------------------------------------------------

int main(void)
{
    int server_fd;
    int client_fd;
    int opt = 1;

    struct sockaddr_in server_addr;
    struct sockaddr_in client_addr;

    socklen_t client_len;

    // Crear directorios
    if ((mkdir(LOG_DIR, 0755) < 0 && errno != EEXIST) ||
        (mkdir(LAST_DIR, 0755) < 0 && errno != EEXIST))
    {
        perror("mkdir");
        return EXIT_FAILURE;
    }

    // SIGCHLD
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));

    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;

    if (sigaction(SIGCHLD, &sa, NULL) < 0)
    {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    // Socket TCP
    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd < 0)
    {
        perror("socket");
        return EXIT_FAILURE;
    }

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
               &opt, sizeof(opt));

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);

    if (bind(server_fd,
             (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0)
    {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    if (listen(server_fd, BACKLOG) < 0)
    {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("Servidor UDP escuchando en puerto %d\n", UDP_PORT);
    printf("Registros: %s\n", LOG_DIR);
    printf("Ultimas mediciones: %s\n", LAST_DIR);
    fflush(stdout);

    while (1)
    {
        client_len = sizeof(client_addr);

        pid_t udp_pid = fork();

        if (udp_pid < 0)
        {
            perror("fork UDP");
            exit(EXIT_FAILURE);
        }

        if (udp_pid == 0)
        {
            // Proceso hijo dedicado a recibir UDP
            receptor_udp();
            exit(EXIT_SUCCESS);
        }

        printf("[TCP] Servidor TCP iniciado en puerto 5000\n");

        client_fd = accept(server_fd,
                           (struct sockaddr *)&client_addr,
                           &client_len);

        if (client_fd < 0)
        {
            if (errno == EINTR)
                continue;

            perror("accept");
            continue;
        }

        printf("Conexion: %s:%d\n",
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));

        fflush(stdout);

        pid_t pid = fork();

        if (pid < 0)
        {
            perror("fork");
            close(client_fd);
            continue;
        }

        if (pid == 0)
        {
            close(server_fd);

            atender_cliente(client_fd);

            close(client_fd);

            _exit(EXIT_SUCCESS);
        }
        else
        {
            printf("Hijo creado: %d\n", pid);
            fflush(stdout);

            close(client_fd);
        }
    }

    close(server_fd);

    return EXIT_SUCCESS;
}
