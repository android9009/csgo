/*
	This is what you think.
*/
#ifndef NEVERLOSE_SDK_HPP
#define NEVERLOSE_SDK_HPP
#include <cstdint>

namespace neverlosesdk
{
	namespace gui
	{
		class Menu
		{
		public:
			char pad0[0x4];
			bool IsOpen;
			char pad1[0x3];
			float Alpha;
			int IsEditingStyle; // normaly -1, when edit style popup visible turns 0
			char pad2[0x8];
		};
	};
};

#endif // NEVERLOSE_SDK_HPP