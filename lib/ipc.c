/*
 * ipc.c
 *
 *  Created on: Sep 28, 2026
 *      Author: HP
 */
#include <inc/syscall.h>
#include <inc/lib.h>


/********************/
/*User IPC Functions*/
/********************/
int ipc_create_data_message(uint8 *data, uint16 length, struct Message* msg)
{
	if (msg == NULL || length > MSG_MAX_SIZE)
		return E_MB_INV_MSG;
	memset(msg->data, 0, MSG_MAX_SIZE);
	if (length > 0 && data != NULL)
		memcpy(msg->data, data, length);
	msg->type = MSG_DATA;
	msg->length = length;
	return 0;
}
int ipc_send(uint32 destMailboxHandle, struct Message *msg)
{
	if (msg == NULL ||(msg->type == MSG_DATA && msg->length > MSG_MAX_SIZE) ||msg->senderID != (uint32)myEnv->env_id)
	{
		return E_MB_OPER_FAILED;
	}
	int ret = sys_ipc_send(destMailboxHandle, msg);
	if (ret < 0)
		panic("ipc_send failed (%d)", ret);

	return 0;
}
int ipc_receive(uint32 srcMailboxHandle, struct Message *msg)
{
	if (msg == NULL ||msg->length > MSG_MAX_SIZE ||(msg->receiverID != (uint32)myEnv->env_id &&msg->receiverID != UINT_MAX))
	{
		return E_MB_OPER_FAILED;
	}
	int ret =sys_ipc_receive(srcMailboxHandle,msg);
	if (ret < 0)
	{
		panic("ipc_receive: kernel receive failed (%d)",
			ret);
	}
	return 0;
}
int ipc_broadcast(uint32 destMailboxHandle, struct Message *msg)
{
	//TODO: [PROJECT'26.IM#5] IPC#2 - [6] ipc_broadcast
	if(msg == NULL){
		return E_MB_OPER_FAILED;
	}

	if(msg->type != MSG_NULL && msg->length > MSG_MAX_SIZE){
		return E_MB_OPER_FAILED;
	}

	if(msg->senderID != (uint32)myEnv->env_id || msg->receiverID != UINT_MAX){
		return E_MB_OPER_FAILED;
	}

	int res = sys_ipc_broadcast(destMailboxHandle , msg);

	if(res < 0){
		panic("ipc_broadcast failed (%d)" , res);
	}

	return 0;
}

/******************************************************************************/
//TODO: [PROJECT'26.IM#5] IPC#2 - [0] GIVEN FUNCTIONS
int ipc_create_mailbox(char *mailboxName)
{
	if (LIST_SIZE(&(myEnv->mailboxHandles.mailbox_handles_list)) == MB_MAX_HANDLES)
	{
		cprintf_colored(TEXT_ERROR_CLR, "[%d] run out of mailbox handles! can't create more\n", myEnv->env_id);
		return E_MB_OPER_FAILED;
	}
	int ret = sys_ipc_create_mailbox(mailboxName);
	if (ret < 0) return E_MB_OPER_FAILED;
	return ret;
}
int ipc_delete_mailbox(uint32 mailboxHandle)
{
	int ret = sys_ipc_delete_mailbox(mailboxHandle);
	if (ret < 0) return E_MB_OPER_FAILED;
	return 0;
}
int ipc_connect(uint32 ownerID, char *mailboxName, uint8 connectType)
{
	if (connectType == MB_OWNER)
	{
		cprintf_colored(TEXT_ERROR_CLR, "[%d] is already the owner of %x mailbox! can't connect to it\n", myEnv->env_id, mailboxName);
		return E_MB_OPER_FAILED;
	}
	if (LIST_SIZE(&(myEnv->mailboxHandles.mailbox_handles_list)) == MB_MAX_HANDLES)
	{
		cprintf_colored(TEXT_ERROR_CLR, "[%d] run out of mailbox handles! can't connect more\n", myEnv->env_id);
		return E_MB_OPER_FAILED;
	}
	int ret = sys_ipc_connect(ownerID, mailboxName, connectType);
	if (ret < 0) return E_MB_OPER_FAILED;
		return ret;
}

int ipc_disconnect(uint32 mailboxHandle)
{
	int ret = sys_ipc_disconnect(mailboxHandle);
	if (ret < 0) return E_MB_OPER_FAILED;
	return 0;
}
/******************************************************************************/

/***********************/
/*User IPC System Calls*/
/***********************/
int sys_ipc_connect(uint32 ownerID, char *mailboxName, uint8 type)
{
	return syscall(SYS_ipc_connect, ownerID, (uint32)mailboxName, (uint32)type, 0, 0);
}
int sys_ipc_disconnect(uint32 mailboxHandle)
{
	return syscall(SYS_ipc_disconnect, mailboxHandle, 0, 0, 0, 0);
}
int sys_ipc_create_mailbox(char *mailboxName)
{
	return syscall(SYS_ipc_create_mailbox, (uint32)mailboxName, 0, 0, 0, 0);
}
int sys_ipc_delete_mailbox(uint32 mailboxHandle)
{
	return syscall(SYS_ipc_delete_mailbox, mailboxHandle, 0, 0, 0, 0);
}
int sys_ipc_send(uint32 destMailboxHandle, struct Message *msg)
{
	return syscall(SYS_ipc_send, destMailboxHandle, (uint32)msg, 0, 0, 0);
}
int sys_ipc_receive(uint32 srcMailboxHandle, struct Message *msg)
{
	return syscall(SYS_ipc_receive, srcMailboxHandle, (uint32)msg, 0, 0, 0);
}
int sys_ipc_broadcast(uint32 destMailboxHandle, struct Message *msg)
{
	return syscall(SYS_ipc_broadcast, destMailboxHandle, (uint32)msg, 0, 0, 0);
}
