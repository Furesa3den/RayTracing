#pragma once
#include "Core/App.h"
#include <chrono>

class ScopedTimer
{
public:
	explicit ScopedTimer(const char* label, const wchar_t* detail = nullptr)
		: m_label(label),
		  m_detail(detail),
		  m_start(std::chrono::steady_clock::now())
	{
	}

	~ScopedTimer()
	{
		const auto end = std::chrono::steady_clock::now();
		const double ms = std::chrono::duration<double, std::milli>(end - m_start).count();
		if (m_detail)
		{
			DebugLog("[Timer] %s (%ls) : %.2f ms\n", m_label, m_detail, ms);
		}
		else
		{
			DebugLog("[Timer] %s : %.2f ms\n", m_label, ms);
		}
	}

	ScopedTimer(const ScopedTimer&) = delete;
	ScopedTimer& operator=(const ScopedTimer&) = delete;

private:
	const char* m_label;
	const wchar_t* m_detail;
	std::chrono::steady_clock::time_point m_start;
};
