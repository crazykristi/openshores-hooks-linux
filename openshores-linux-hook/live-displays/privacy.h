#pragma once
#include <QString>

// For recordings: an unnamed system is called after its place in the galaxy (DaSolarSystem::CatalogName), so its name tells where it is.
namespace live
{
bool Hiding();						// As chosen in the hook launcher; looked at again every two seconds.
QString Hidden(const QString& text);	// Without such names and without a sector's coordinates; empty if it was only a name.
}
