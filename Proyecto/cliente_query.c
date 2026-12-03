
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

typedef SOCKET socket_t;

#define CLOSE_SOCKET closesocket
#define INVALID_SOCK INVALID_SOCKET

#else

#include <unistd.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>

typedef int socket_t;

#define CLOSE_SOCKET close
#define INVALID_SOCK (-1)

#endif

//#define SERVER_IP "192.168.1.3"
#define SERVER_IP "172.24.109.235"
#define SERVER_PORT 5000
#define BUFFER_SIZE 512

int enviar_todo(socket_t sock, const char *mensaje)
{
    size_t total = 0;
    size_t longitud = strlen(mensaje);

    while (total < longitud)
    {
        int n = send(sock, mensaje + total,
                     (int)(longitud - total), 0);

        if (n <= 0)
            return -1;

        total += (size_t)n;
    }

    return 0;
}

int recibir_linea(socket_t sock, char *buffer, size_t tam)
{
    size_t pos = 0;
    char c;

    while (pos < tam - 1)
    {
        int n = recv(sock, &c, 1, 0);

        if (n <= 0)
            return -1;

        if (c == '\n')
            break;

        if (c != '\r')
            buffer[pos++] = c;
    }

    buffer[pos] = '\0';

    return (int)pos;
}

int recibir_respuesta(socket_t sock)
{
    char linea[512];

    while (1)
    {
        int n = recibir_linea(sock, linea, sizeof(linea));

        if (n < 0)
        {
            printf("Error recibiendo respuesta\n");
            return -1;
        }

        if (strcmp(linea, "END") == 0)
            return 0;

        if (strcmp(linea, "BYE") == 0)
        {
            printf("Servidor: BYE\n");
            return 1;
        }

        printf("%s\n", linea);
    }
}

// Enviar todos los bytes
int send_all(socket_t sock, const char *data, size_t len)
{
    size_t total = 0;

    while (total < len)
    {
#ifdef _WIN32
        int n = send(sock, data + total,
                     (int)(len - total), 0);
#else
        ssize_t n = send(sock, data + total,
                         len - total, MSG_NOSIGNAL);
#endif

        if (n <= 0)
            return -1;

        total += (size_t)n;
    }

    return 0;
}

// Recibir una linea
int recv_line(socket_t sock, char *buffer, size_t size)
{
    size_t pos = 0;

    while (pos < size - 1)
    {
        char c;

#ifdef _WIN32
        int n = recv(sock, &c, 1, 0);
#else
        ssize_t n = recv(sock, &c, 1, 0);
#endif

        if (n <= 0)
            return -1;

        if (c == '\n')
            break;

        if (c != '\r')
            buffer[pos++] = c;
    }

    buffer[pos] = '\0';

    return (int)pos;
}

void cliente_interactivo(socket_t sock)
{
    char usuario[32];
    char password[64];
    char mensaje[256];
    char comando[512];

    /* AUTENTICACION */

    printf("Usuario: ");
    fflush(stdout);

    if (fgets(usuario, sizeof(usuario), stdin) == NULL)
        return;

    usuario[strcspn(usuario, "\r\n")] = '\0';

    printf("Password: ");
    fflush(stdout);

    if (fgets(password, sizeof(password), stdin) == NULL)
        return;

    password[strcspn(password, "\r\n")] = '\0';

    snprintf(mensaje, sizeof(mensaje),
             "AUTH %s %s\n", usuario, password);

    if (enviar_todo(sock, mensaje) < 0)
    {
        printf("Error enviando autenticacion\n");
        return;
    }

    /* RECIBIR RESPUESTA DE AUTENTICACION */

    if (recibir_linea(sock, mensaje, sizeof(mensaje)) < 0)
    {
        printf("Servidor desconectado\n");
        return;
    }

    if (strcmp(mensaje, "OK AUTH") != 0)
    {
        printf("Autenticacion rechazada: %s\n", mensaje);
        return;
    }

    printf("\nAutenticacion correcta.\n");

    /* BUCLE DE COMANDOS */

    while (1)
    {
        printf("\nComando> ");
        fflush(stdout);

        if (fgets(comando, sizeof(comando), stdin) == NULL)
            break;

        comando[strcspn(comando, "\r\n")] = '\0';

        if (strlen(comando) == 0)
            continue;

        snprintf(mensaje, sizeof(mensaje), "%s\n", comando);

        if (enviar_todo(sock, mensaje) < 0)
        {
            printf("Error enviando comando\n");
            break;
        }

        if (strcmp(comando, "QUIT") == 0)
        {
            recibir_linea(sock, mensaje, sizeof(mensaje));
            printf("Servidor: %s\n", mensaje);
            break;
        }

        int resultado = recibir_respuesta(sock);

        if (resultado != 0)
            break;
    }
}

void main(void)
{
    socket_t sockfd;
    struct sockaddr_in server_addr;

#ifdef _WIN32

    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        printf("Error inicializando Winsock\n");
        return;
    }

#endif

    // Crear socket
    sockfd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (sockfd == INVALID_SOCK)
    {
        printf("Error creando socket\n");
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT);

    if (inet_pton(AF_INET, SERVER_IP,
                  &server_addr.sin_addr) != 1)
    {
        printf("IP invalida\n");
        CLOSE_SOCKET(sockfd);
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }

    // Conectar al servidor
    printf("Conectando a %s:%d...\n",
           SERVER_IP, SERVER_PORT);

    if (connect(sockfd,
                (struct sockaddr *)&server_addr,
                sizeof(server_addr)) != 0)
    {
        printf("No se pudo conectar al servidor\n");

        CLOSE_SOCKET(sockfd);
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }

    printf("Conexion establecida!\n");

    cliente_interactivo(sockfd);

    CLOSE_SOCKET(sockfd);

#ifdef _WIN32
    WSACleanup();
#endif

    return;
}
