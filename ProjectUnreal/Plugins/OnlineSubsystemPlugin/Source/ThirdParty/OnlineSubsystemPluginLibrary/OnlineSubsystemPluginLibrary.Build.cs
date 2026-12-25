// Fill out your copyright notice in the Description page of Project Settings.

using System.IO;
using UnrealBuildTool;

public class OnlineSubsystemPluginLibrary : ModuleRules
{
	public OnlineSubsystemPluginLibrary(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
		PublicDefinitions.Add("FORCE_ANSI_ALLOCATOR=1");

		PublicSystemIncludePaths.Add("$(ModuleDir)/Public");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// Add the import library
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "x64", "Release", "datachannel.lib"));
			// The DLL and the OpenSSL DLLs it needs ship inside the plugin, and are staged with packaged builds
			foreach (string Dll in new[] { "datachannel.dll", "libssl-3-x64.dll", "libcrypto-3-x64.dll" })
			{
				RuntimeDependencies.Add("$(PluginDir)/Binaries/ThirdParty/OnlineSubsystemPluginLibrary/Win64/" + Dll);
			}
			// Delay-load the DLL, so we can load it from the right place first
			PublicDelayLoadDLLs.Add("datachannel.dll");

			// Headers
			PublicSystemIncludePaths.Add("$(PluginDir)/Source/ThirdParty/OnlineSubsystemPluginLibrary/include");
		}
	}
}
