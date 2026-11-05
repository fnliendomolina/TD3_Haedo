/* Ejercicio 4 - 4
*****************************************************************************************************************************
Escriba un proceso que espere al mismo tiempo strings por una Named PIPE /tmp/tdiii_pipe, e ingresos por el teclado. 
Por cada ingreso debe escribir en consola el mensaje precedido de “[PIPE]:”, o “[KEYB]:”, según su procedencia
*****************************************************************************************************************************
*/

/*
*********************************************************************************************************
*                          	Headers
*********************************************************************************************************
*/

#include <stdio.h>
#include <signal.h>
#include <sys/types.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/wait.h>
#include <string.h>

#define BUF_SIZE 256

/*
*********************************************************************************************************
*                           main()
*********************************************************************************************************
*/

int main(void) 
{
	// Variables para la FIFO y mensaje a almacenar para luego mostrar en consola
    int fifo_fd;
    char buffer[BUF_SIZE];
    // Variables para select ()
    fd_set readfds;
    int max_fd;
    int ret;
    int salir;

    // Creo nodo de nombre td3_fifo1
    // comunico procesos aunque no sean padre-hijo
    // 0666 Permisos de lectura y escritura para propietario, grupo y otros
    mknod("tdiii_pipe", S_IFIFO | 0666, 0);

    // Abro la FIFO en modo lectura no bloqueante
    if((fifo_fd = open("tdiii_pipe", O_RDONLY | O_NONBLOCK)) == -1)
	{
	  //no se pudo abrir, termino programa
	  printf("Error al intentar abrir fifo\n");
	  exit(1);
	}

      printf("Esperando datos...\n");
      printf("Escribí algo por teclado o mandá algo a tdiii_pipe\n");

    do
    {
	    // Antes de usar select() siempre debo hacer esto:
		FD_ZERO(&readfds);              //Inicializa (pone a 0) el conjunto readfdsPadre. Siempre llamar antes de usar FD_SET
		FD_SET(STDIN_FILENO, &readfds); //Añade el teclado al conjunto readfds. select() avisa cuando haya datos para leer en este descriptor
		FD_SET(fifo_fd, &readfds);      //Añade la fifo al conjunto readfds. select() avisa cuando haya datos para leer en este descriptor

		// Calcular el descriptor más alto
        max_fd = (fifo_fd > STDIN_FILENO) ? fifo_fd : STDIN_FILENO;

        // Esperar indefinidamente hasta que haya datos
        // Monitorea FIFO por medio de FD
        // permite saber cuándo uno o varios descriptores están listos para 
        // realizar una operación de lectura, sin tener que consultar cada uno individualmente.
        // Cantidad de descriptores que se van a examinar (desde 0 hasta max_fd)
        // 	Conjunto de descriptores que queremos monitorear para lectura.
        ret = select(max_fd + 1, &readfds, NULL, NULL, NULL); // NO USAR else if con los valores de retorno de select(), usar if solo
        if (ret == -1) 
        {
            perror("select");
            break;
        }
        if (FD_ISSET(STDIN_FILENO, &readfds)) // Si hay actividad en el teclado entro aca
        {
    	    if (fgets(buffer, BUF_SIZE, stdin) != NULL) 
    	    {
	            buffer[strcspn(buffer, "\n")] = '\0'; // sacar '\n'
	            printf("[KEYB]: %s\n", buffer);
	            if(!strcmp(buffer,"salir")) //Si por teclado se escribe salir, termino
	            	salir = 1;
            }
        }
        //echo "Hola soy fede" > tdiii_pipe
        if (FD_ISSET(fifo_fd, &readfds)) // Si hay actividad en la fifo entro aca
        {
        	if(read(fifo_fd, buffer, BUF_SIZE) > 0) // Leo la FIFO
	  		{
				printf("[PIPE]: %s\n", buffer);
			}
			else // Si se cerro la FIFO del otro lado (cuando termina de mandar por consola a la fifo se cierra), la reabro
			{
			    close(fifo_fd);
			    fifo_fd = open("tdiii_pipe", O_RDONLY | O_NONBLOCK);
			}
        }

    }while(!salir);
// Cierro fifo
close(fifo_fd);
printf("Fin de lectura.Salgo...\n");
// Termino
return 0;
}
