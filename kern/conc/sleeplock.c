// Sleeping locks

#include "inc/types.h"
#include "inc/x86.h"
#include "inc/memlayout.h"
#include "inc/mmu.h"
#include "inc/environment_definitions.h"
#include "inc/assert.h"
#include "inc/string.h"
#include "sleeplock.h"
#include "channel.h"
#include "../cpu/cpu.h"
#include "../cpu/sched.h"
#include "../proc/user_environment.h"

/************************************************************************************/
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//TODO: [PROJECT'26.GM#4] BLOCKING - [0] GIVEN FUNCTIONS

void init_sleeplock(struct sleeplock *lk, char *name)
{
	init_channel(&(lk->chan), "sleep lock channel");

	char prefix[30] = "lock of sleeplock - ";
	char guardName[30 + NAMELEN];

	strcconcat(prefix, name, guardName);

	init_kspinlock(&(lk->lk), guardName);

	strcpy(lk->name, name);

	lk->locked = 0;
	lk->pid = 0;
}

int holding_sleeplock(struct sleeplock *lk)
{
	int r;

	acquire_kspinlock(&(lk->lk));

	struct Env *currentEnv = get_cpu_proc();

	if (currentEnv == NULL)
	{
		r = 0;
	}
	else
	{
		r =
			lk->locked &&
			(lk->pid == currentEnv->env_id);
	}

	release_kspinlock(&(lk->lk));

	return r;
}

/************************************************************************************/

//=====================================================================================//
//============================== REQUIRED FUNCTIONS ===================================//
//=====================================================================================//

void acquire_sleeplock(struct sleeplock *lk)
{
	if (lk == NULL)
		panic("acquire_sleeplock: lock is NULL");

	struct Env *currentEnv =
		get_cpu_proc();

	if (currentEnv == NULL)
		panic("acquire_sleeplock: no running process");

	acquire_kspinlock(&(lk->lk));

	while (lk->locked)
	{
		sleep(
			&(lk->chan),
			&(lk->lk));
	}

	lk->locked = 1;
	lk->pid = currentEnv->env_id;

	release_kspinlock(&(lk->lk));
}

void release_sleeplock(struct sleeplock *lk)
{
	if (lk == NULL)
		panic("release_sleeplock: lock is NULL");

	struct Env *currentEnv =
		get_cpu_proc();

	if (currentEnv == NULL)
		panic("release_sleeplock: no running process");

	acquire_kspinlock(&(lk->lk));

	if (!lk->locked ||
		lk->pid != currentEnv->env_id)
	{
		release_kspinlock(&(lk->lk));

		panic(
			"release_sleeplock: process doesn't hold the lock");
	}

	lk->locked = 0;
	lk->pid = 0;

	wakeup_all(&(lk->chan));

	release_kspinlock(&(lk->lk));
}
