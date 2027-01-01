#pragma once
// Counters of -botLog: why a computer player did not begin a building. Only written for the log, the match never reads them.
struct BotBuildLog
{
	Int begun = 0, begunAll = 0, passes = 0, unsafe = 0, noDozer = 0, cantMake = 0, poor = 0, enemyInWay = 0, noPlace = 0, stuck = 0, noChoice = 0;
	char lastUnsafe[200] = {};
	char lastStuck[100] = {};
};
extern BotBuildLog TheBotBuildLog[];
