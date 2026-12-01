#include "System/pch.h"
#include "System/CherrySprout.h"

#include "Apps/TcdProject/Headers/TcdProject.h"

_Use_decl_annotations_

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int nShowCmd)
{
    TcdProject app;
    return CherrySprout::Run(app, hInstance, lpCmdLine, nShowCmd);
}