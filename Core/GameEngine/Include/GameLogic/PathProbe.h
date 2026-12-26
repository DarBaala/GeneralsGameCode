// PathProbe.h: -pathProbe (analysis build only). Every top level path search is written to pathprobe.csv in the user
// data folder (kind, unit, owner, cells, time, result, why a failed search failed, who asked), and every logic frame to
// pathframes.csv (time of the parts of GameLogic::update and of the path searches in it). Reads game state only, so a
// replay stays equal with and without the switch. Lines are kept in memory and written at the end of the match.
#pragma once

class Object;
class LocomotorSet;
struct Coord3D;

namespace PathProbe
{
	enum Kind
	{
		K_FIND, K_CLOSEST, K_ATTACK, K_SAFE, K_PATCH, K_MOVEAWAY, K_GROUND, K_PATHCOST, K_COUNT
	};
	enum Section
	{
		S_SCRIPT, S_TERRAIN, S_CRC, S_COMMANDS, S_OBJECTS, S_PATHQUEUE, S_PLAYERS, S_BUILD, S_PARTITION, S_DESTROY, S_REST, S_COUNT
	};
	enum Request
	{
		R_PATH, R_ATTACK, R_APPROACH, R_SAFE
	};

	extern bool s_on;
	extern unsigned s_expanded;	///< cells taken off the open list (examineNeighboringCells calls)
	extern unsigned s_hcells;	///< zone level cells of the hierarchical search
	/// -pathFix <bits> (prototypes, change the game, only to measure a gain): 1 remember failed findPath per unit, start and goal
	/// cell for 10 s or until the zones change; 2 a unit that failed to reach the same goal again waits 1, 2, 4, 8 s before it
	/// asks again; 4 findPath gives up when the zone level search found no way.
	extern unsigned s_fix;
	extern unsigned s_epoch;	///< counts zone changes (structures placed or removed, bridges)
	extern int s_lastHier;	///< zone level search of the last findPath: 0 no way, 1 way, 2 not run
	int failStreak(const Object *obj, const Coord3D *goal);	///< failed searches of this unit to this goal in a row (pathFix 2)

	__int64 ticks();
	void frameBegin();
	void section(Section s);	///< adds the time since the last section (or frameBegin) to s
	void frameEnd();
	void noteRequest(const Object *obj, Request r, const Object *victim = nullptr);
	void markQueue();
	bool memoFailed(const Object *obj, const Coord3D *from, const Coord3D *to);
	void memoStore(const Object *obj, const Coord3D *from, const Coord3D *to, bool found, unsigned cells);
	void noteGoalResult(const Object *obj, const Coord3D *goal, bool reached);	///< searches from now to the S_PATHQUEUE section are queue searches
	void shutdown();

	class Scope
	{
	public:
		Scope(Kind k, const Object *obj, const LocomotorSet *loco, const Coord3D *from, const Coord3D *to);
		~Scope();
		void result(int outcome) { m_outcome = outcome; }	///< 0 ok, 1 fail, 2 closest cell instead of the goal
		bool active() const { return m_active; }
		void memoHit() { m_memo = true; }
		enum { OK = 0, FAIL = 1, PARTIAL = 2 };
	private:
		Scope(const Scope &);
		Scope &operator=(const Scope &);
		bool m_active;
		bool m_memo;
		int m_kind;
		int m_outcome;
		const Object *m_obj;
		const LocomotorSet *m_loco;
		float m_from[3], m_to[3];
		unsigned m_exp0, m_h0;
		__int64 m_t0;
		unsigned m_stack[6];
	};
}
