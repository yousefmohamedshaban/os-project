/*
 * channel.c
 *
 *  Created on: Sep 22, 2024
 *      Author: HP
 */

#include "channel.h"
#include <kern/proc/user_environment.h>
#include <kern/cpu/sched.h>
#include <kern/cpu/cpu.h>
#include <inc/string.h>
#include <inc/disk.h>

/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.GM#4] BLOCKING - [0] GIVEN FUNCTIONS
//===============================
// 1) INITIALIZE THE CHANNEL:
//===============================
// initialize its lock & queue
void init_channel(struct Channel *chan, char *name)
{
	strcpy(chan->name, name);
	init_queue(&(chan->queue));
}
/************************************************************************************/

//=====================================================================================//
//============================== REQUIRED FUNCTIONS ===================================//
//=====================================================================================//

//===============================
// 2) SLEEP ON A GIVEN CHANNEL:
//===============================
// Atomically release lock and sleep on chan.
// Reacquires lock when awakened.
// Ref: xv6-x86 OS code
void sleep(struct Channel *chan, struct kspinlock* lk)
{
	if (chan == NULL)
		panic("sleep: channel is NULL");

	if (lk == NULL)
		panic("sleep: lock is NULL");

	struct Env *currentEnv = get_cpu_proc();

	if (currentEnv == NULL)
		panic("sleep: no running process");

	if (!holding_kspinlock(lk))
		panic("sleep: lock is not held");

	acquire_kspinlock(&ProcessQueues.qlock);

	release_kspinlock(lk);

	currentEnv->env_status = ENV_BLOCKED;

	enqueue(&(chan->queue), currentEnv);

	sched();

	release_kspinlock(&ProcessQueues.qlock);

	acquire_kspinlock(lk);
}

//==================================================
// 3) WAKEUP ONE BLOCKED PROCESS ON A GIVEN CHANNEL:
//==================================================
// Wake up ONE process sleeping on chan.
// The qlock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes
void wakeup_one(struct Channel *chan)
{
	if (chan == NULL)
		return;

	acquire_kspinlock(&ProcessQueues.qlock);

	struct Env *env =
		dequeue(&(chan->queue));

	if (env != NULL)
	{
		sched_insert_ready(env);
	}

	release_kspinlock(&ProcessQueues.qlock);
}

//====================================================
// 4) WAKEUP ALL BLOCKED PROCESSES ON A GIVEN CHANNEL:
//====================================================
// Wake up all processes sleeping on chan.
// The queues lock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes
void wakeup_all(struct Channel *chan)
{
	if (chan == NULL)
		return;

	acquire_kspinlock(&ProcessQueues.qlock);

	struct Env *env = NULL;

	while ((env = dequeue(&(chan->queue))) != NULL)
	{
		sched_insert_ready(env);
	}

	release_kspinlock(&ProcessQueues.qlock);
}
