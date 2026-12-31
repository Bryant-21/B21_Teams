#pragma once

namespace b21teams::ownhome {
// The settlement list of a dismissal, Send home and the workshop's Move also offers a companion's original home.
void Install();
void InstallCoSave();
void Bind(RE::BSScript::IVirtualMachine* vm);
}
