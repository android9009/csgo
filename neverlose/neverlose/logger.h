#ifndef NEVERLOSE_LOGGER_H
#define NEVERLOSE_LOGGER_H
#include <ios>

#define ENTER_LOGGER(logger) logger.section()

class clogger
{
public:
	template<typename T>
	clogger& operator<<(const T&) { return *this; }

	clogger& operator<<(std::ios_base& (*)(std::ios_base&)) { return *this; }
};

class clog_manager
{
public:
	clogger section() const { return {}; }
};

#endif // NEVERLOSE_LOGGER_H