This is where the service goes.

# Running locally

You need Unreal Engine 5.8, installed with the Epic Games Launcher. The project refers to the engine
as `5.8`. If Unreal asks you to pick an engine, fix the engine's registration on your PC instead,
because picking one rewrites `ProjectUnreal.uproject`. Don't commit that change.

You need the .NET 9 SDK and a Redis server on `localhost:6379`. Redis runs as a Docker container
in WSL, see [Infra/redis](../Infra/redis/README.md).

Then, from this folder:

    dotnet run --project GameService --launch-profile http

`GameService/GameService.http` has a request for each endpoint.

## Trying it on one PC

With Redis and the service running, start two copies of the game from a terminal:

    <engine>\Engine\Binaries\Win64\UnrealEditor-Win64-DebugGame.exe <repo>\ProjectUnreal\ProjectUnreal.uproject -game -windowed -ResX=960 -ResY=540 -log

In the first, open the console (F10 or `~`) and run `Host`. Its log shows `Hosting session: <id>`.
In the second, run `ConnectSession <id>`. It loads the host's map.

Game traffic goes over the WebRTC data channel: each side relays Unreal's UDP packets through a
local port (`MLTKUdpBridge` in the plugin).

## Settings

| Setting | Default | Environment variable |
|---|---|---|
| Redis address | `localhost:6379` | `ConnectionStrings__Redis` |
| Minutes session data is kept | `60` | `SessionStore__TtlMinutes` |

A session stays alive while its host is polling, and expires afterwards.

## Playing over LAN

On the machine running the service, listen on all interfaces and allow TCP 5117 through the firewall:

    dotnet run --project GameService --launch-profile http -- --urls http://0.0.0.0:5117

Start each game with `-MLTKServiceUrl=http://<service-machine-ip>:5117`, or set `ServiceUrl`
under `[OnlineSubsystemPlugin]` in `ProjectUnreal/Config/DefaultEngine.ini`.

The service has no authentication, so only do this on a network you trust.

## Tests

    dotnet test GameService.Tests

The tests use an in-memory store and don't need Redis.

# Third-party libraries

The prebuilt Win64 libraries are in the repository, stored with [Git LFS](https://git-lfs.com/).
Git for Windows includes it. Run `git lfs install` once, before cloning. If you cloned without it,
run `git lfs pull`.

Paths are under `ProjectUnreal/Plugins/OnlineSubsystemPlugin/`:

| Files | Folder |
| --- | --- |
| `datachannel.dll`, `libssl-3-x64.dll`, `libcrypto-3-x64.dll` | `Binaries/ThirdParty/OnlineSubsystemPluginLibrary/Win64/` |
| `datachannel.lib` | `Source/ThirdParty/OnlineSubsystemPluginLibrary/x64/Release/` |

Versions: libdatachannel 0.24.2 ([source](https://github.com/paullouisageneau/libdatachannel), MPL-2.0),
OpenSSL 3.6.1 ([source](https://github.com/openssl/openssl), Apache-2.0).
When updating them, replace the headers in `include/rtc/` as well.

# Docker image

    * Build the project with dotnet.
     docker run --rm -v $(pwd):/app -w /app mcr.microsoft.com/dotnet/sdk:8.0 dotnet publish -c Release -o out

    * Build the docker image
     sudo docker build -t fipz/rpc-service .

    * Run it
     sudo docker run -p 5249:8080 fipz/rpc-service
