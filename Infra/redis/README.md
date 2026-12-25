# Redis

Redis for `Service/GameService`, run as a Docker container in WSL.

## Once per machine

1. In PowerShell **as administrator**, install WSL with Ubuntu, then reboot:

       wsl --install -d Ubuntu

2. Open Ubuntu, create your Linux user when asked, then install Docker:

       cd /mnt/<drive>/<path-to-repo>/Infra/redis
       bash setup-wsl.sh

3. Close that terminal.

## Every time

In an Ubuntu terminal, from this folder:

    docker compose up -d --wait      # start
    docker compose exec redis redis-cli ping
    docker compose down              # stop

Keep the Ubuntu terminal open while you play. WSL shuts an idle distribution down,
and the container stops with it.

The service, running on Windows, reaches Redis at `localhost:6379`, which is its default.

To see what is stored:

    docker compose exec redis redis-cli --scan
