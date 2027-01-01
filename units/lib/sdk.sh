# For build.sh and check.sh: Korg's SDK, at the version we use, in $sdk. Fetched once.
sdk="${LOGUE_SDK:-$HOME/src/logue-sdk}"
if [ ! -d "$sdk/.git" ]; then
  echo "Getting Korg's SDK, once only..."
  git clone -q https://github.com/korginc/logue-sdk.git "$sdk"
  git -C "$sdk" checkout -q e78b16c6068b1c30fc072f2aebb8da5eef6c005c
fi
need_docker() {
  command -v docker >/dev/null || { echo "Docker isn't installed. Get Docker Desktop, open it once, then run this again."; exit 1; }
  docker info >/dev/null 2>&1 || { echo "Docker is installed but not running. Open Docker Desktop, wait until it says running, then try again."; exit 1; }
}
