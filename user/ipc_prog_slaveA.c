#include <inc/lib.h>

extern volatile bool printStats;

void _main(void)
{
	printStats = 0;

	int32 parentenvID = sys_getparentenvid();
	int ret, delay;
	char setValCmd[NAMELEN] = "__SetVal@";
	char getValCmd[NAMELEN] = "__GetVal@";
	char cmd[NAMELEN] ;
	struct Message msg ;
	struct Message nullMsg; nullMsg.type = MSG_NULL;

	/*[1] GET SHARED VARIABLE, SEMAPHORE SEL, check-finishing counter*/
	int *X, *protType, *finishedCount;
	X = malloc(sizeof(int)) ;
	protType = malloc(sizeof(int)) ;
	finishedCount = malloc(sizeof(int)) ;

	msg.senderID = myEnv->env_parent_id; msg.receiverID = myEnv->env_id;
	//get index & value of X in shared area of the kernel utilities
	ret = ipc_receive(0, &msg); assert(ret == 0);
	char indexOfX[4] ; strncpy(indexOfX, (char*)msg.data, msg.length);
	strcconcat(getValCmd, indexOfX, cmd); sys_utilities(cmd, (uint32)X);
	//get index & value of protType in shared area of the kernel utilities
	ret = ipc_receive(0, &msg); assert(ret == 0);
	char indexOfprotType[4] ; strncpy(indexOfprotType, (char*)msg.data, msg.length);
	strcconcat(getValCmd, indexOfprotType, cmd); sys_utilities(cmd, (uint32)protType);
	//get index & value of finishedCount in shared area of the kernel utilities
	ret = ipc_receive(0, &msg); assert(ret == 0);
	char indexOffinishedCount[4] ; strncpy(indexOffinishedCount, (char*)msg.data, msg.length);
	strcconcat(getValCmd, indexOffinishedCount, cmd); sys_utilities(cmd, (uint32)finishedCount);

	int mbHandleT, mbHandleFinished, mbHandleFinishedCountMutex;
	if (*protType == 1)
	{
		//Connect to the public MBs
		mbHandleT = ipc_connect(myEnv->env_parent_id, "T", MB_SENDER); assert(mbHandleT >= 0);
		mbHandleFinished = ipc_connect(myEnv->env_parent_id, "Finished", MB_SENDER); assert(mbHandleFinished >= 0);
		mbHandleFinishedCountMutex = ipc_connect(myEnv->env_parent_id, "FinishedCountMutex", MB_RECEIVER); assert(mbHandleFinishedCountMutex >= 0);
		inctst();
	}


	/*[2] DO THE JOB*/
	int Y ;
	//random delay
	delay = RAND(2000, 10000);
	env_sleep(delay);

	strcconcat(getValCmd, indexOfX, cmd); sys_utilities(cmd, (uint32)X);
	Y = (*X) * 2 ;

	//random delay
	delay = RAND(2000, 10000);
	env_sleep(delay);

	(*X) = Y ;
	strcconcat(setValCmd, indexOfX, cmd); sys_utilities(cmd, *X);

	//random delay
	delay = RAND(2000, 10000);
	env_sleep(delay);

	if (*protType == 1)
	{
		nullMsg.senderID = myEnv->env_id;
		ret = ipc_send(mbHandleT, &nullMsg); assert(ret == 0);
	}

	/*[3] DELETE LOCAL MAILBOX*/
	char delCmd[NAMELEN] = "__DeleteMyMailbox__";
	sys_utilities(delCmd, 0);

	/*[4] DECLARE FINISHING*/
	if (*protType == 1)
	{
		nullMsg.senderID = myEnv->env_id;
		ret = ipc_send(mbHandleFinished, &nullMsg); assert(ret == 0);

		msg.receiverID = myEnv->env_id;
		ret = ipc_receive(mbHandleFinishedCountMutex, &msg); assert(ret == 0);
		{
			strcconcat(getValCmd, indexOffinishedCount, cmd); sys_utilities(cmd, (uint32)finishedCount);
			(*finishedCount)++ ;
			strcconcat(setValCmd, indexOffinishedCount, cmd); sys_utilities(cmd, *finishedCount);
		}
		ipc_disconnect(mbHandleFinishedCountMutex);
		mbHandleFinishedCountMutex = ipc_connect(myEnv->env_parent_id, "FinishedCountMutex", MB_SENDER); assert(mbHandleFinishedCountMutex >= 0);
		msg.senderID = myEnv->env_id;
		ret = ipc_send(mbHandleFinishedCountMutex, &msg); assert(ret == 0);
	}
	else
	{
		sys_lock_cons();
		{
			strcconcat(getValCmd, indexOffinishedCount, cmd); sys_utilities(cmd, (uint32)finishedCount);
			(*finishedCount)++ ;
			strcconcat(setValCmd, indexOffinishedCount, cmd); sys_utilities(cmd, *finishedCount);
		}
		sys_unlock_cons();
	}


	cprintf_colored(TEXT_light_magenta, "%~Process A is finished\n");
}
