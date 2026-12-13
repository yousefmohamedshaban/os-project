// Scenario that tests the usage of shared variables
#include <inc/lib.h>

void
_main(void)
{
	int ret;
	char setValCmd[NAMELEN] = "__SetVal@";
	char getValCmd[NAMELEN] = "__GetVal@";
	char cmd[NAMELEN] ;

	struct Message msg ;
	struct Message nullMsg; nullMsg.type = MSG_NULL;

	/*[0] CREATE ProcessA & ProcessB*/
	//Create the 2 processes
	int32 envIdProcessA = sys_create_env("ipc_prog_slaveA", (myEnv->page_WS_max_size),(myEnv->page_2nd_WS_size), (myEnv->percentage_of_WS_pages_to_be_removed));
	int32 envIdProcessB = sys_create_env("ipc_prog_slaveB", (myEnv->page_WS_max_size), (myEnv->page_2nd_WS_size),(myEnv->percentage_of_WS_pages_to_be_removed));

	/*[1] CREATE SHARED VARIABLE & INITIALIZE IT*/
	int *X ;
	X = malloc(sizeof(int)) ;
	char indexOfX[4] = "7";
	ret = ipc_create_data_message((uint8*)indexOfX, strlen(indexOfX), &msg);
	assert(ret == 0);
	msg.senderID = myEnv->env_id;
	msg.receiverID = envIdProcessA ; ret = ipc_send(0, &msg); assert(ret == 0);
	msg.receiverID = envIdProcessB ; ret = ipc_send(0, &msg); assert(ret == 0);

	*X = 5;
	strcconcat(setValCmd, indexOfX, cmd); sys_utilities(cmd, *X);

	/*[2] SPECIFY WHETHER TO USE SEMAPHORE OR NOT*/
	char select;
	sys_lock_cons();
	{
		cprintf("%~Which type of concurrency protection do you want to use? \n") ;
		cprintf("%~	0) Nothing (Use IPC#1 ONLY)\n") ;
		cprintf("%~	1) IPC (Use both IPC#1 & IPC#2)\n") ;
		do
		{
			cprintf("%~your choice (0, 1): ") ;
			select = getchar() ;
			cputchar(select);
			cputchar('\n');
		}while (select != '0' && select != '1');
	}
	sys_unlock_cons();

	/*[3] SHARE THIS SELECTION WITH OTHER PROCESSES*/
	int *protType ;
	protType = malloc(sizeof(int)) ;
	char indexOfprotType[4] = "17";
	ret = ipc_create_data_message((uint8*)indexOfprotType, strlen(indexOfprotType), &msg);
	assert(ret == 0);
	msg.senderID = myEnv->env_id;
	msg.receiverID = envIdProcessA ; ret = ipc_send(0, &msg); assert(ret == 0);
	msg.receiverID = envIdProcessB ; ret = ipc_send(0, &msg); assert(ret == 0);

	*protType = 0 ;
	if (select == '1') 		*protType = 1 ;

	strcconcat(setValCmd, indexOfprotType, cmd); sys_utilities(cmd, *protType);

	int mbHandleT, mbHandleFinished, mbHandleFinishedCountMutex;
	int *numOfFinished ;
	if (*protType == 1)
	{
		mbHandleT = ipc_create_mailbox("T"); assert(mbHandleT >= 0);
		mbHandleFinished = ipc_create_mailbox("Finished"); assert(mbHandleFinished >= 0);
		mbHandleFinishedCountMutex = ipc_create_mailbox("FinishedCountMutex"); assert(mbHandleFinishedCountMutex >= 0);
		nullMsg.senderID = myEnv->env_id;
		ret = ipc_send(mbHandleFinishedCountMutex, &nullMsg); assert(ret == 0);
	}

	//Create the check-finishing counter
	numOfFinished = malloc(sizeof(int)) ;
	*numOfFinished = 0 ;
	char indexOfnumOfFinished[4] = "117";
	ret = ipc_create_data_message((uint8*)indexOfnumOfFinished, strlen(indexOfnumOfFinished), &msg);
	assert(ret == 0);
	msg.senderID = myEnv->env_id;
	msg.receiverID = envIdProcessA ; ret = ipc_send(0, &msg); assert(ret == 0);
	msg.receiverID = envIdProcessB ; ret = ipc_send(0, &msg); assert(ret == 0);

	strcconcat(setValCmd, indexOfnumOfFinished, cmd); sys_utilities(cmd, *numOfFinished);

	/*[4] RUN ProcessA & ProcessB*/
	rsttst();
	//Run the 2 processes
	sys_run_env(envIdProcessA);
	sys_run_env(envIdProcessB);
	if (*protType == 1)
	{
		//Wait for connection Ack from both slaves
		while (gettst() != 2);
	}

	/*[5] WAIT TILL FINISHING BOTH PROCESSES*/
	if (*protType == 1)
	{
		msg.receiverID = myEnv->env_id;
		ret = ipc_receive(mbHandleFinished, &msg);	assert(ret == 0);
		msg.receiverID = myEnv->env_id;
		ret = ipc_receive(mbHandleFinished, &msg);	assert(ret == 0);
	}
	else
	{
		do{
			strcconcat(getValCmd, indexOfnumOfFinished, cmd); sys_utilities(cmd, (uint32)numOfFinished);
		} while (*numOfFinished != 2) ;
	}

	strcconcat(getValCmd, indexOfX, cmd); sys_utilities(cmd, (uint32)X);

	/*[6] PRINT X*/
	cprintf_colored(TEXT_light_magenta, "%~\n====================\nFinal value of X = %d\n====================\n", *X);

	/*[6] DELETE LOCAL MAILBOX*/
	char delCmd[NAMELEN] = "__DeleteMyMailbox__";
	sys_utilities(delCmd, 0);

	if (*protType == 0)
	{
		if (*X == 12 || *X == 11 || *X == 10 || *X == 6) cprintf_colored(TEXT_light_green, "%~Congratulations... test concurrency using IPC is finished successfully\n");
		else cprintf_colored(TEXT_TESTERR_CLR, "%~ERROR! unexpected final value for the variable X\n");
	}
	else if (*protType == 1)
	{
		ret = ipc_delete_mailbox(mbHandleT); assert(ret == 0);
		ret = ipc_delete_mailbox(mbHandleFinished); assert(ret == 0);
		ret = ipc_delete_mailbox(mbHandleFinishedCountMutex); assert(ret == 0);
		if (*X == 11) cprintf_colored(TEXT_light_green, "%~Congratulations... test concurrency using IPC is finished successfully\n");
		else cprintf_colored(TEXT_TESTERR_CLR, "%~ERROR! unexpected final value for the variable X\n");
	}
	return;
}
