/*
 * ipc.c
 *
 *  Created on: Sep 28, 2026
 *      Author: HP
 */
#include <kern/ipc/ipc.h>
#include <kern/mem/kheap.h>
#include <kern/proc/user_environment.h>
#include <kern/cpu/cpu.h>
#include <inc/error.h>
#include <inc/string.h>
#include <kern/cpu/sched.h>
static struct kspinlock mblist_lock;
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
/******************************************************************************/
//TODO: [PROJECT'26.IM#5] IPC#2 - [0] GIVEN FUNCTIONS
//=============================
// [1] Allocate MailboxHandle:
//=============================
//Allocate MailboxHandle object from the local storage of the given env
//Return:
//	a) if found: new MailboxHandle object
//	b) else: NULL
struct MailboxHandle* allocate_mailbox_handle(struct Env* e)
{
	struct MailboxHandle* handle = LIST_FIRST(&(e->__fmbhl__));
	if (handle == NULL) return NULL;
	LIST_REMOVE(&(e->__fmbhl__), handle);
	return handle;
}
//===========================
// [2] Free MailboxHandle:
//===========================
//Free MailboxHandle object by adding it to the local storage of the given env
void free_mailbox_handle(struct Env* e, struct MailboxHandle* mailboxHandle)
{
	if (mailboxHandle == NULL) return ;
	memset(mailboxHandle, 0, sizeof(struct MailboxHandle));
	LIST_INSERT_HEAD(&(e->__fmbhl__), mailboxHandle);
}
/******************************************************************************/

//=====================================================================================//
//============================== REQUIRED FUNCTIONS ===================================//
//=====================================================================================//

/**********************/
/*Kernel IPC Functions*/
/**********************/
int ipc_create_env_mailbox(struct Env *e, uint32 mailboxSize)
{
	if (e == NULL)
		return E_MB_OPER_FAILED;
	struct Mailbox *mb =(struct Mailbox*)kmalloc(sizeof(struct Mailbox));
	if (mb == NULL)
		return E_NO_MEM;
	memset(mb, 0, sizeof(struct Mailbox));
	int32 generation =(e->env_id + (1 << ENVGENSHIFT))& ~(NEARPOW2NENV - 1);
	if (generation <= 0)
		generation = (1 << ENVGENSHIFT);
	mb->ownerID = generation | (e - envs);
	mb->msgsMaxCnt = mailboxSize;
	mb->msgsCnt = 0;
	LIST_INIT(&(mb->messages));
	init_channel(
		&(mb->blockedSenders),
		"mailbox blocked senders");
	init_channel(&(mb->blockedReceivers),"mailbox blocked receivers");
	init_kspinlock(&(mb->lk),"mailbox lock");
	e->myMailBox = mb;
	return 0;
}
int ipc_delete_env_mailbox(struct Env *e)
{
	if (e == NULL)
		return E_MB_INV_REQUEST;
	struct Mailbox *mb = e->myMailBox;
	if (mb == NULL)
		return E_MB_NOT_EXIST;
	acquire_kspinlock(&(mb->lk));
	struct Message *msg;
	while ((msg = LIST_FIRST(&(mb->messages))) != NULL)
	{
		LIST_REMOVE(&(mb->messages), msg);
		kfree(msg);
	}
	mb->msgsCnt = 0;
	struct Env *sender = NULL;
	LIST_FOREACH(sender, &(mb->blockedSenders.queue), Env)
	{
		struct Mailbox *smb = sender->myMailBox;
		if (smb == NULL || smb == mb)
			continue;
		struct Message *inv = (struct Message *) kmalloc(sizeof(struct Message));
		if (inv == NULL)
			continue;
		memset(inv, 0, sizeof(struct Message));
		inv->senderID = e->env_id;
		inv->receiverID = sender->env_id;
		inv->type = MSG_SEND_INV_MB;
		inv->length = 0;
		acquire_kspinlock(&(smb->lk));
		LIST_INSERT_TAIL(&(smb->messages), inv);
		smb->msgsCnt++;
		wakeup_one(&(smb->blockedReceivers));
		release_kspinlock(&(smb->lk));
	}
	wakeup_all(&(mb->blockedSenders));
	release_kspinlock(&(mb->lk));
	e->myMailBox = NULL;
	memset(mb, 0, sizeof(struct Mailbox));
	kfree(mb);
	return 0;
}
int ipc_get_mailbox(uint32 mailboxHandle, struct Mailbox **mb, uint8 connectType)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [5] ipc_get_mailbox
	struct Env * currentEnv = get_cpu_proc();
	struct MailboxHandle *newHandle = (struct MailboxHandle *)(mailboxHandle | 0x80000000);
	struct MailboxHandle *tempHandle;
	int found = 0;

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);

	LIST_FOREACH(tempHandle , &currentEnv->mailboxHandles.mailbox_handles_list ,MailboxHandle ){

		if(tempHandle == newHandle){
			found = 1;
			break;
		}
	}

	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	if(found == 0){
		return E_MB_NOT_EXIST;
	}

	if(connectType != MB_OWNER && connectType != MB_SENDER && connectType != MB_RECEIVER){
		return E_MB_INV_REQUEST;
	}

	struct Mailbox * nowMail = (struct Mailbox *)newHandle->mailboxVA;

	if(nowMail->ownerID == currentEnv->env_id){
		if(mb != NULL){
			*mb = nowMail;
		}
		return 0;
	}

	if(connectType == MB_OWNER){
		return E_MB_INV_OWNER;
	}

	found = 0;
	acquire_kspinlock(&nowMail->lk);

	if(connectType == MB_SENDER){
		for(int i = 0 ; i < MB_MAX_SENDERS ; i++){
			if(nowMail->senders[i] == currentEnv->env_id){
				found = 1;
			}
		}
	}
	else if(connectType == MB_RECEIVER){
		for(int i = 0 ; i < MB_MAX_RECEIVERS ; i++){
			if(nowMail->receivers[i] == currentEnv->env_id){
				found = 1;
			}
		}
	}

	release_kspinlock(&nowMail->lk);

	if(found == 0){
		return E_MB_INV_REQUEST;
	}

	if(mb != NULL){
		*mb = nowMail;
	}
	return 0;
}


/*************************/
/*Kernel IPC System Calls*/
/*************************/
int sys_ipc_send(uint32 destMailboxHandle, struct Message *msg)
{
	if (msg == NULL)
		return E_MB_INV_REQUEST;
	struct Env *dest = NULL;
	struct Mailbox *mb = NULL;
	if (destMailboxHandle == 0)
	{
		if (envid2env(msg->receiverID, &dest, 0) < 0)
			return E_MB_NOT_EXIST;
		if (dest == NULL || dest->myMailBox == NULL)
			return E_MB_NOT_EXIST;
		mb = dest->myMailBox;
	}
	else
	{
		int ret = ipc_get_mailbox(destMailboxHandle, &mb, MB_SENDER);
		if (ret != 0)
			return ret;
	}
	struct Message *kmsg =(struct Message*)kmalloc(sizeof(struct Message));
	if (kmsg == NULL)
		return E_MB_OPER_FAILED;
	memcpy(kmsg, msg, sizeof(struct Message));
	acquire_kspinlock(&(mb->lk));
	while (mb->msgsCnt >= mb->msgsMaxCnt)
	{
		sleep(&(mb->blockedSenders), &(mb->lk));
	}
	LIST_INSERT_TAIL(&(mb->messages), kmsg);
	mb->msgsCnt++;
	wakeup_one(&(mb->blockedReceivers));
	release_kspinlock(&(mb->lk));
	return 0;
}
int sys_ipc_receive(uint32 srcMailboxHandle, struct Message *msg)
{
	if (msg == NULL)
		return E_MB_INV_REQUEST;
	struct Env *curenv = get_cpu_proc();
	if (curenv == NULL)
		return E_MB_OPER_FAILED;
	struct Mailbox *mb = NULL;
	if (srcMailboxHandle == 0)
	{
		mb = curenv->myMailBox;
	}
	else
	{
		int ret = ipc_get_mailbox(srcMailboxHandle, &mb, MB_RECEIVER);
		if (ret != 0)
			return ret;
	}
	if (mb == NULL)
		return E_MB_NOT_EXIST;
	acquire_kspinlock(&(mb->lk));
	while (mb->msgsCnt == 0)
	{
		sleep(&(mb->blockedReceivers), &(mb->lk));
	}
	struct Message *kmsg =
		LIST_FIRST(&(mb->messages));
	LIST_REMOVE(&(mb->messages), kmsg);
	mb->msgsCnt--;
	if (mb->msgsCnt == 0)
		wakeup_all(&(mb->blockedSenders));
	else
		wakeup_one(&(mb->blockedSenders));
	release_kspinlock(&(mb->lk));
	memcpy(msg, kmsg, sizeof(struct Message));
	kfree(kmsg);
	return 0;
}
int sys_ipc_create_mailbox(char *mailboxName)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [1] sys_ipc_create_mailbox
	//Your code is here
	//Comment the following line
	acquire_kspinlock(&mblist_lock);
	if(LIST_SIZE(&mailbox_list)==MB_MAX_LIST_SIZE){
		release_kspinlock(&mblist_lock);
		return E_MB_LIST_FULL;
	}
	struct Mailbox *newmail;
	struct Env * currentEnv = get_cpu_proc();

	LIST_FOREACH(newmail , &mailbox_list ,Mailbox ){

		if((currentEnv->env_id ==newmail->ownerID)  &&!strcmp(mailboxName ,newmail->name)){
			release_kspinlock(&mblist_lock);
			return E_MB_EXIST;
		}
	}

	struct Mailbox * nowMail = kmalloc(sizeof(struct Mailbox));

	if(nowMail == NULL){
		release_kspinlock(&mblist_lock);
		return E_NO_MEM;
	}

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);

	struct MailboxHandle *newHandle = allocate_mailbox_handle( currentEnv);

	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	if(newHandle==NULL){
			kfree(nowMail);
			release_kspinlock(&mblist_lock);
			return E_MB_HANDLES_FULL;
		}
		memset(nowMail , 0 , sizeof(struct Mailbox));

	nowMail->ownerID = currentEnv->env_id;
	strlcpy(nowMail->name , mailboxName,NAMELEN);
	nowMail->msgsCnt  = 0 ;
	nowMail->msgsMaxCnt =MB_MAX_MESSAGES;
	LIST_INIT(&nowMail->messages);
	init_channel(&nowMail->blockedSenders , "blocked_senders");
	init_channel(&nowMail->blockedReceivers , "blocked_receivers");
	init_kspinlock(&nowMail->lk , "mailbox_lock");

	newHandle->mailboxVA = (uint32)nowMail;
	newHandle->connectionType = MB_OWNER;

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);
	LIST_INSERT_TAIL(&currentEnv->mailboxHandles.mailbox_handles_list ,newHandle);
	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	LIST_INSERT_TAIL(&mailbox_list ,nowMail);
	release_kspinlock(&mblist_lock);

	int res = (uint32)newHandle & 0x7fffffff;

	return res;
}

int sys_ipc_delete_mailbox(uint32 mailboxHandle)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [2] sys_ipc_delete_mailbox
	struct Env * currentEnv = get_cpu_proc();
	struct Mailbox * nowMail = NULL;

	int res = ipc_get_mailbox(mailboxHandle , &nowMail , MB_OWNER);

	if(res != 0){
		return res;
	}
	struct MailboxHandle *newHandle = (struct MailboxHandle *)(mailboxHandle | 0x80000000);

	acquire_kspinlock(&mblist_lock);

	uint32 registered[MB_MAX_SENDERS + MB_MAX_RECEIVERS];
	int cnt = 0;
	struct Message *msg;

	acquire_kspinlock(&nowMail->lk);

	while((msg = LIST_FIRST(&nowMail->messages)) != NULL){
		LIST_REMOVE(&nowMail->messages , msg);
		kfree(msg);
	}
	nowMail->msgsCnt = 0;

	for(int i = 0 ; i < MB_MAX_SENDERS ; i++){
		if(nowMail->senders[i] != 0){
			registered[cnt++] = nowMail->senders[i];
			nowMail->senders[i] = 0;
		}
	}
	for(int i = 0 ; i < MB_MAX_RECEIVERS ; i++){
		if(nowMail->receivers[i] != 0){
			registered[cnt++] = nowMail->receivers[i];
			nowMail->receivers[i] = 0;
		}
	}

	release_kspinlock(&nowMail->lk);

	for(int i = 0 ; i < cnt ; i++){
		struct Env * regEnv = NULL;
		if(envid2env(registered[i] , &regEnv , 0) != 0){
			continue;
		}

		struct MailboxHandle *tempHandle;
		acquire_kspinlock(&regEnv->mailboxHandles.handleslock);

		LIST_FOREACH(tempHandle , &regEnv->mailboxHandles.mailbox_handles_list ,MailboxHandle ){

			if(tempHandle->mailboxVA == (uint32)nowMail){
				LIST_REMOVE(&regEnv->mailboxHandles.mailbox_handles_list , tempHandle);
				free_mailbox_handle(regEnv , tempHandle);
				break;
			}
		}
		release_kspinlock(&regEnv->mailboxHandles.handleslock);
	}

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);
	LIST_REMOVE(&currentEnv->mailboxHandles.mailbox_handles_list ,newHandle);
	free_mailbox_handle(currentEnv , newHandle);
	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	int blockedCnt = 0;
	struct Env * blockedEnv = NULL;
	struct Mailbox * localMail = NULL;
	struct Message * invMsg = NULL;

	acquire_kspinlock(&nowMail->lk);

	//tell the blocked senders that this mailbox is invalid
	LIST_FOREACH(blockedEnv , &nowMail->blockedSenders.queue ,Env ){

		blockedCnt++;
		localMail = blockedEnv->myMailBox;
		if(localMail == NULL){
			continue;
		}

		invMsg = kmalloc(sizeof(struct Message));
		if(invMsg == NULL){
			continue;
		}
		memset(invMsg , 0 , sizeof(struct Message));
		invMsg->senderID = currentEnv->env_id;
		invMsg->receiverID = blockedEnv->env_id;
		invMsg->type = MSG_SEND_INV_MB;
		invMsg->length = 0;

		acquire_kspinlock(&localMail->lk);
		LIST_INSERT_TAIL(&localMail->messages ,invMsg);
		localMail->msgsCnt++;
		wakeup_one(&localMail->blockedReceivers);
		release_kspinlock(&localMail->lk);
	}

	//tell the blocked receivers that this mailbox is invalid
	LIST_FOREACH(blockedEnv , &nowMail->blockedReceivers.queue ,Env ){

		blockedCnt++;
		localMail = blockedEnv->myMailBox;
		if(localMail == NULL){
			continue;
		}

		invMsg = kmalloc(sizeof(struct Message));
		if(invMsg == NULL){
			continue;
		}
		memset(invMsg , 0 , sizeof(struct Message));
		invMsg->senderID = currentEnv->env_id;
		invMsg->receiverID = blockedEnv->env_id;
		invMsg->type = MSG_RCV_INV_MB;
		invMsg->length = 0;

		acquire_kspinlock(&localMail->lk);
		LIST_INSERT_TAIL(&localMail->messages ,invMsg);
		localMail->msgsCnt++;
		wakeup_one(&localMail->blockedReceivers);
		release_kspinlock(&localMail->lk);
	}

	//wake up all of them (they will find the invalid message in their local mailbox)
	wakeup_all(&nowMail->blockedSenders);
	wakeup_all(&nowMail->blockedReceivers);

	release_kspinlock(&nowMail->lk);

	LIST_REMOVE(&mailbox_list ,nowMail);
	release_kspinlock(&mblist_lock);

	if(blockedCnt == 0){
		memset(nowMail , 0 , sizeof(struct Mailbox));
		kfree(nowMail);
	}

	return 0;
}

int sys_ipc_connect(uint32 ownerID, char *mailboxName, uint8 connectType)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [3] sys_ipc_connect
	struct Env * currentEnv = get_cpu_proc();
	struct Mailbox *newmail;
	struct Mailbox * nowMail = NULL;

	if(connectType != MB_SENDER && connectType != MB_RECEIVER){
		return E_MB_INV_REQUEST;
	}

	acquire_kspinlock(&mblist_lock);

	LIST_FOREACH(newmail , &mailbox_list ,Mailbox ){

		if(newmail->ownerID == ownerID  &&!strcmp(mailboxName ,newmail->name)){
			nowMail = newmail;
			break;
		}
	}

	if(nowMail == NULL){
		release_kspinlock(&mblist_lock);
		return E_MB_NOT_EXIST;
	}

	if(nowMail->ownerID == currentEnv->env_id){
		release_kspinlock(&mblist_lock);
		return E_MB_INV_REQUEST;
	}

	acquire_kspinlock(&nowMail->lk);

	for(int i = 0 ; i < MB_MAX_SENDERS ; i++){
		if(nowMail->senders[i] == currentEnv->env_id){
			release_kspinlock(&nowMail->lk);
			release_kspinlock(&mblist_lock);
			return E_MB_ENV_CONNECTED;
		}
	}
	for(int i = 0 ; i < MB_MAX_RECEIVERS ; i++){
		if(nowMail->receivers[i] == currentEnv->env_id){
			release_kspinlock(&nowMail->lk);
			release_kspinlock(&mblist_lock);
			return E_MB_ENV_CONNECTED;
		}
	}

	uint32 *arr = nowMail->senders;
	int max = MB_MAX_SENDERS;
	if(connectType == MB_RECEIVER){
		arr = nowMail->receivers;
		max = MB_MAX_RECEIVERS;
	}

	int slot = -1;
	for(int i = 0 ; i < max ; i++){
		if(arr[i] == 0){
			slot = i;
			break;
		}
	}

	if(slot == -1){
		release_kspinlock(&nowMail->lk);
		release_kspinlock(&mblist_lock);
		return E_MB_OPER_FAILED;
	}

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);

	struct MailboxHandle *newHandle = allocate_mailbox_handle( currentEnv);

	if(newHandle == NULL){
		release_kspinlock(&currentEnv->mailboxHandles.handleslock);
		release_kspinlock(&nowMail->lk);
		release_kspinlock(&mblist_lock);
		return E_MB_HANDLES_FULL;
	}

	arr[slot] = currentEnv->env_id;

	newHandle->mailboxVA = (uint32)nowMail;
	newHandle->connectionType = connectType;
	LIST_INSERT_TAIL(&currentEnv->mailboxHandles.mailbox_handles_list ,newHandle);

	release_kspinlock(&currentEnv->mailboxHandles.handleslock);
	release_kspinlock(&nowMail->lk);
	release_kspinlock(&mblist_lock);

	int res = (uint32)newHandle & 0x7fffffff;

	return res;
}

int sys_ipc_disconnect(uint32 mailboxHandle)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [4] sys_ipc_disconnect
	struct Env * currentEnv = get_cpu_proc();
	struct MailboxHandle *newHandle = (struct MailboxHandle *)(mailboxHandle | 0x80000000);
	struct MailboxHandle *tempHandle;
	int found = 0;
	uint8 connectType = 0;

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);

	LIST_FOREACH(tempHandle , &currentEnv->mailboxHandles.mailbox_handles_list ,MailboxHandle ){

		if(tempHandle == newHandle){
			found = 1;
			connectType = tempHandle->connectionType;
			break;
		}
	}

	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	if(found == 0){
		return E_MB_NOT_EXIST;
	}

	if(connectType == MB_OWNER){
		return E_MB_INV_REQUEST;
	}

	struct Mailbox * nowMail = NULL;
	int res = ipc_get_mailbox(mailboxHandle , &nowMail , connectType);

	if(res != 0){
		return res;
	}

	acquire_kspinlock(&nowMail->lk);

	if(connectType == MB_SENDER){
		for(int i = 0 ; i < MB_MAX_SENDERS ; i++){
			if(nowMail->senders[i] == currentEnv->env_id){
				nowMail->senders[i] = 0;
				break;
			}
		}
	}
	else{
		for(int i = 0 ; i < MB_MAX_RECEIVERS ; i++){
			if(nowMail->receivers[i] == currentEnv->env_id){
				nowMail->receivers[i] = 0;
				break;
			}
		}
	}

	release_kspinlock(&nowMail->lk);

	acquire_kspinlock(&currentEnv->mailboxHandles.handleslock);
	LIST_REMOVE(&currentEnv->mailboxHandles.mailbox_handles_list ,newHandle);
	free_mailbox_handle(currentEnv , newHandle);
	release_kspinlock(&currentEnv->mailboxHandles.handleslock);

	return 0;
}


int sys_ipc_broadcast(uint32 destMailboxHandle, struct Message *msg)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [7] sys_ipc_broadcast
	if(msg == NULL){
		return E_MB_INV_REQUEST;
	}

	struct Mailbox * nowMail = NULL;
	int res = ipc_get_mailbox(destMailboxHandle , &nowMail , MB_SENDER);

	if(res != 0){
		return res;
	}

	if(msg->type == MSG_DATA && msg->length > MSG_MAX_SIZE){
		return E_MB_INV_MSG;
	}

	uint32 receivers[MB_MAX_RECEIVERS];
	int cnt = 0;

	acquire_kspinlock(&nowMail->lk);

	for(int i = 0 ; i < MB_MAX_RECEIVERS ; i++){
		if(nowMail->receivers[i] != 0){
			receivers[cnt++] = nowMail->receivers[i];
		}
	}

	release_kspinlock(&nowMail->lk);

	int failed = 0;

	for(int i = 0 ; i < cnt ; i++){
		struct Env * recEnv = NULL;

		if(envid2env(receivers[i] , &recEnv , 0) != 0 || recEnv->myMailBox == NULL){
			failed++;
			continue;
		}
		struct Mailbox * localMail = recEnv->myMailBox;

		struct Message * newMsg = kmalloc(sizeof(struct Message));

		if(newMsg == NULL){
			failed++;
			continue;
		}

		memcpy(newMsg , msg , sizeof(struct Message));
		newMsg->receiverID = receivers[i];

		if(msg->type == MSG_NULL){
			newMsg->length = 0;
		}
		else{
			newMsg->type = MSG_DATA;
		}

		acquire_kspinlock(&localMail->lk);

		if(localMail->msgsCnt >= localMail->msgsMaxCnt){
			release_kspinlock(&localMail->lk);
			kfree(newMsg);
			failed++;
			continue;
		}

		LIST_INSERT_TAIL(&localMail->messages ,newMsg);
		localMail->msgsCnt++;
		wakeup_one(&localMail->blockedReceivers);
		release_kspinlock(&localMail->lk);
	}

	return failed;
}
