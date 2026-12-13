#include <inc/lib.h>
#include <user/arrayOperations.h>

//Functions Declarations
void ArrayStats(int *Elements, int NumOfElements, int64 *mean, int64 *var, int *min, int *max, int *med);
int KthElement(int *Elements, int NumOfElements, int k);
int QSort(int *Elements,int NumOfElements, int startIndex, int finalIndex, int kIndex);

void _main(void)
{
	int32 envID = sys_getenvid();
	int32 parentenvID = sys_getparentenvid();
	char parentid[20] ;
	ltostr(parentenvID, parentid);

	int ret;
	/*[1] GET SEMAPHORES*/
#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	struct semaphore ready = get_semaphore(parentenvID, "Ready");
	struct semaphore finished = get_semaphore(parentenvID, "Finished");
#elif CONC_PRIMITIVE == USE_MAILBOX
	//Connect to Ready MB
	int readyHandle = ipc_connect(myEnv->env_parent_id, "ready", MB_RECEIVER);
	assert(readyHandle >= 0);
	//Acknowledge connection
	struct Message nullMsg ; nullMsg.type = MSG_NULL;
	nullMsg.senderID = myEnv->env_id; nullMsg.receiverID = myEnv->env_parent_id;
	ipc_send(0, &nullMsg);
#endif

	/*[2] WAIT A READY SIGNAL FROM THE MASTER*/
#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char _waitCmd1[64] = "__KSem@0@Wait@"; char waitCmd1[100] ; strcconcat(_waitCmd1, parentid, waitCmd1);
	sys_utilities(waitCmd1, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	wait_semaphore(ready);
#elif CONC_PRIMITIVE == USE_MAILBOX
	struct Message msg;
	msg.receiverID = UINT_MAX;
	ret = ipc_receive(0, &msg);
	assert(ret == 0);
#endif

	/*[3] GET SHARED VARs*/
	//Get the cons_mutex ownerID
	int* consMutexOwnerID = sget(parentenvID, "cons_mutex ownerID") ;
	assert(*consMutexOwnerID == myEnv->env_parent_id);
#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	struct semaphore cons_mutex = get_semaphore(*consMutexOwnerID, "Console Mutex");
#elif CONC_PRIMITIVE == USE_MAILBOX
	//Connect to Console Mutex MB
	int consMutexHandle = ipc_connect(myEnv->env_parent_id, "cons_mutex", MB_RECEIVER);
	assert(consMutexHandle >= 0);
#endif

	//Get the shared array & its size
	int *numOfElements = NULL;
	int *sharedArray = NULL;
	sharedArray = sget(parentenvID,"arr") ;
	numOfElements = sget(parentenvID,"arrSize") ;

	/*[4] DO THE JOB*/
	int64 mean;
	int64 var ;
	int min ;
	int max ;
	int med ;

	//take a copy from the original array
	int *tmpArray;
	tmpArray = smalloc("tmpArr", sizeof(int) * *numOfElements, 0) ;
	int i ;
	for (i = 0 ; i < *numOfElements ; i++)
	{
		tmpArray[i] = sharedArray[i];
	}

	ArrayStats(tmpArray ,*numOfElements, &mean, &var, &min, &max, &med);

#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char waitCmd2[64] = "__KSem@2@Wait";
	sys_utilities(waitCmd2, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	wait_semaphore(cons_mutex);
#elif CONC_PRIMITIVE == USE_MAILBOX
	msg.receiverID = myEnv->env_id;
	ret = ipc_receive(consMutexHandle, &msg);
	assert(ret == 0);
#endif
	{
		cprintf("Stats Calculations are Finished!!!!\n") ;
		cprintf("will share the results & notify the master now...\n");
	}
#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char signalCmd1[64] = "__KSem@2@Signal";
	sys_utilities(signalCmd1, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	signal_semaphore(cons_mutex);
#elif CONC_PRIMITIVE == USE_MAILBOX
	ipc_disconnect(consMutexHandle);
	consMutexHandle = ipc_connect(myEnv->env_parent_id, "cons_mutex", MB_SENDER);
	msg.senderID = myEnv->env_id;
	ret = ipc_send(consMutexHandle, &msg);
	assert(ret == 0);
#endif

	/*[3] SHARE THE RESULTS & DECLARE FINISHING*/
	int64 *shMean, *shVar;
	int *shMin, *shMax, *shMed;
	shMean = smalloc("mean", sizeof(int64), 0) ; *shMean = mean;
	shVar = smalloc("var", sizeof(int64), 0) ; *shVar = var;
	shMin = smalloc("min", sizeof(int), 0) ; *shMin = min;
	shMax = smalloc("max", sizeof(int), 0) ; *shMax = max;
	shMed = smalloc("med", sizeof(int), 0) ; *shMed = med;

#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char waitCmd3[64] = "__KSem@2@Wait";
	sys_utilities(waitCmd3, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	wait_semaphore(cons_mutex);
#elif CONC_PRIMITIVE == USE_MAILBOX
	ipc_disconnect(consMutexHandle);
	consMutexHandle = ipc_connect(myEnv->env_parent_id, "cons_mutex", MB_RECEIVER);
	msg.receiverID = myEnv->env_id;
	ret = ipc_receive(consMutexHandle, &msg);
	assert(ret == 0);
#endif
	{
		cprintf("Stats app says GOOD BYE :)\n") ;
	}
#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char signalCmd3[64] = "__KSem@2@Signal";
	sys_utilities(signalCmd3, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	signal_semaphore(cons_mutex);
#elif CONC_PRIMITIVE == USE_MAILBOX
	ipc_disconnect(consMutexHandle);
	consMutexHandle = ipc_connect(myEnv->env_parent_id, "cons_mutex", MB_SENDER);
	msg.senderID = myEnv->env_id;
	ret = ipc_send(consMutexHandle, &msg);
	assert(ret == 0);
#endif

#if CONC_PRIMITIVE == USE_KERN_SEMAPHORE
	char _signalCmd2[64] = "__KSem@1@Signal@";  char signalCmd2[100] ; strcconcat(_signalCmd2, parentid, signalCmd2);
	sys_utilities(signalCmd2, 0);
#elif CONC_PRIMITIVE == USE_USER_SEMAPHORE
	signal_semaphore(finished);
#elif CONC_PRIMITIVE == USE_MAILBOX
	nullMsg.senderID = myEnv->env_id; nullMsg.receiverID = myEnv->env_parent_id;
	ret = ipc_send(0, &nullMsg);
	assert(ret == 0);
#endif
}



///Kth Element
int KthElement(int *Elements, int NumOfElements, int k)
{
	return QSort(Elements, NumOfElements, 0, NumOfElements-1, k-1) ;
}


int QSort(int *Elements,int NumOfElements, int startIndex, int finalIndex, int kIndex)
{
	if (startIndex >= finalIndex) return Elements[finalIndex];

	int pvtIndex = RAND(startIndex, finalIndex) ;
	Swap(Elements, startIndex, pvtIndex);

	int i = startIndex+1, j = finalIndex;

	while (i <= j)
	{
		while (i <= finalIndex && Elements[startIndex] >= Elements[i]) i++;
		while (j > startIndex && Elements[startIndex] < Elements[j]) j--;

		if (i <= j)
		{
			Swap(Elements, i, j);
		}
	}

	Swap( Elements, startIndex, j);

	if (kIndex == j)
		return Elements[kIndex] ;
	else if (kIndex < j)
		return QSort(Elements, NumOfElements, startIndex, j - 1, kIndex);
	else
		return QSort(Elements, NumOfElements, i, finalIndex, kIndex);
}

void ArrayStats(int *Elements, int NumOfElements, int64 *mean, int64 *var, int *min, int *max, int *med)
{
	int i ;
	*mean =0 ;
	*min = 0x7FFFFFFF ;
	*max = 0x80000000 ;
	for (i = 0 ; i < NumOfElements ; i++)
	{
		(*mean) += Elements[i];
		if (Elements[i] < (*min))
		{
			(*min) = Elements[i];
		}
		if (Elements[i] > (*max))
		{
			(*max) = Elements[i];
		}
	}

	(*med) = KthElement(Elements, NumOfElements, (NumOfElements+1)/2);

	(*mean) /= NumOfElements;
	(*var) = 0;
	for (i = 0 ; i < NumOfElements ; i++)
	{
		(*var) += (int64)((Elements[i] - (*mean))*(Elements[i] - (*mean)));
	}
	(*var) /= NumOfElements;
}
