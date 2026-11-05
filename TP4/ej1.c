/* Ejercicio 4 - 1
*****************************************************************************************************************************
Escribir un programa que cree un proceso hijo que imprima un mensaje a fin de identificarse escribiendo su número de proceso. 
El proceso padre queda esperando por stdin. Cuando recibe “S” por dicha entrada, le envía una señal SIGUSR1 al hijo, el hijo 
acusa recibo de la misma y termina la ejecución.
No deben quedar procesos en estado ZOMBIE (defunct).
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
#include <sys/ipc.h>
#include <sys/msg.h>

/*
*********************************************************************************************************
*                          Prototipos de funcion
*********************************************************************************************************
*/

void handlerSigUsr1(int val);

/*
*********************************************************************************************************
*                          Variables globales
*********************************************************************************************************
*/

char childAlive=0; //flag para mantener al hijo vivo mientras 

/*
*********************************************************************************************************
*                               main()
*********************************************************************************************************
*/

int main(int argc, char** argv)
{
  char tecla = 'A';
  int pid, childPid;
	pid=getpid();
	printf("Padre: tengo PID %d.\n", pid);
	
	// creo proceso hijo
	childPid = fork();
	if(!childPid)
	{//Proceso Hijo
	  pid=getpid();
	  childAlive=1;
	  // cargo handler
	  signal(SIGUSR1, handlerSigUsr1); //Cuando el padre envie esta señal con kill al hijo, el hijo la captura y la atiende el handler
	  //imprimir texto y esperar hasta que el padre lo indique
	  while(childAlive){
	    printf("Hijo: tengo PID %d.\n", pid);
	    // duermo el proceso durante 1 segundo
	    sleep(1);
	  }
	  exit(0);
	  
	}
	else
	{//Proceso padre
	  printf("Padre: escriba 'S' y enter para terminar ejecución\n");
	  //espera por la tecla S
	  while(tecla != 'S')
	    tecla = getchar();
	  //envio la señal para terminar el proceso del hijo
	  kill(childPid, SIGUSR1);	  
	}
		  
	printf("Padre: salgo del proceso\n");
	// termino, regreso sin errores
	return 0;
}

/*
*********************************************************************************************************
*                                             handlerSigUsr1()
*********************************************************************************************************
*/

void handlerSigUsr1(int val)
{  
	// espero la señal SIGCHLD de cualquier hijo
	wait(0);
	// dejo de mantener vivo al child
	childAlive=0;
}