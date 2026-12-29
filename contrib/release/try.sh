#!/usr/bin/env bash
# try.sh <folder with the programs> <new data folder> [port]: a short trial of a package, on Linux and Windows.
# It makes a private chain without any connection: two kinds of wallets, all kinds of addresses, payments, a restart, a passphrase
# and staking. Then it starts with the data folder of an older version.
export LC_ALL=C.UTF-8
set -u

B=$1; D=$2; P=${3:-28461}
N=0; BAD=0
T=$(($(date +%s) - 864000)) # the clock of the node: ten days ago, and it goes on by ten minutes for each payment
OPT="-regtest -rpcport=$P"

ok() {
  N=$((N+1))
  if [ "$2" = "$3" ]; then echo "ok    $1"; else BAD=$((BAD+1)); echo "FAIL  $1: '$2' instead of '$3'"; fi
}
cli() { "$B/kotia-cli" $OPT -datadir="$D" "$@" 2>&1 | tr -d '\r'; }
# wait_for_node <file with its output>. Not with -rpcwait: kotia-cli reads the password before it connects, and that can be too
# early. On Windows it happens often, because Windows tries a closed port again for a while.
wait_for_node() {
  local answer i
  for i in $(seq 60); do
    answer=$(cli getblockcount)
    case $answer in [0-9]*) return ;; esac
    sleep 1
  done
  echo "FAIL  the node does not start: $answer"
  cat "$1"
  exit 1
}
start() {
  "$B/kotiad" $OPT -datadir="$D" -connect=0 -listen=0 -discover=0 -dnsseed=0 -testlowdifficulty \
    -mocktime=$T -staking="${3:-0}" ${2:-} > "$D/out.$1" 2>&1 &
  wait_for_node "$D/out.$1"
}
stop() { cli stop > /dev/null; wait; }
later() { T=$((T + 600)); cli setmocktime $T > /dev/null; }
mine() { later; cli generatetoaddress "$1" "$FIRST" > /dev/null; later; }
# one <wallet> <command> <name>: one value of an answer
one() { cli -rpcwallet="$1" "$2" | sed -n "s/^ *\"$3\": \"*\([^\",]*\)\"*,*$/\1/p" | head -1; }
confirmations() { cli -rpcwallet="$1" gettransaction "$2" | sed -n 's/^  "confirmations": \([0-9]*\),/\1/p'; }
inputs() { cli getrawtransaction "$1" true | grep -c '"sequence"'; }

test ! -e "$D" || { echo "$D is there already"; exit 1; }
mkdir -p "$D"
"$B/kotiad" --version 2>&1 | tr -d '\r' | head -1
start 1
cli -named createwallet wallet_name=words mnemonic=true > /dev/null
cli -named createwallet wallet_name=old descriptors=false > /dev/null
ok "a wallet with words" "$(one words getwalletinfo format) $(one words getwalletinfo descriptors)" "sqlite true"
ok "a wallet of the old kind" "$(one old getwalletinfo format) $(one old getwalletinfo descriptors)" "bdb false"
FIRST=$(cli -rpcwallet=words getnewaddress)
mine 40
ok "40 blocks" "$(cli getblockcount)" 40

for w in old words; do
  if [ $w = old ]; then from=words; else from=old; fi
  case $w in
    old) kinds="legacy p2sh-segwit bech32 q q-segwit" ;;
    words) kinds="legacy p2sh-segwit bech32 bech32m q q-segwit" ;;
  esac
  count=0
  for k in $kinds; do
    case $k in
      q) a=$(cli -rpcwallet=$w getnewpqaddress) ;;
      q-segwit) a=$(cli -rpcwallet=$w getnewpqaddress "" q-segwit) ;;
      *) a=$(cli -rpcwallet=$w getnewaddress "" "$k") ;;
    esac
    t=$(cli -rpcwallet=$from sendtoaddress "$a" 5)
    ok "$w: 5 coins to $k ($a)" "$(printf %s "$t" | tr -d 0-9a-f | wc -c | tr -d ' ') $(printf %s "$t" | wc -c | tr -d ' ')" "0 64"
    count=$((count+1))
  done
  mine 1
  # All kinds of coins in one payment: every kind of signature is made and checked
  if [ $w = old ]; then
    ok "$w: balance" "$(cli -rpcwallet=old getbalance)" "$((count*5)).00000000"
    back=$(cli -rpcwallet=words getnewaddress)
    t=$(cli -rpcwallet=old sendall "[\"$back\"]" | sed -n 's/^ *"txid": "\([0-9a-f]*\)".*/\1/p')
    ok "$w: one payment with all kinds of coins" "$(inputs "$t")" "$count"
    mine 11
    ok "$w: the payment is in a block" "$(confirmations old "$t")" 11
    # Coins for the way back
    cli -rpcwallet=words sendtoaddress "$(cli -rpcwallet=old getnewaddress)" 100 > /dev/null
    mine 1
  else
    back=$(cli -rpcwallet=old getnewaddress)
    coins=$(cli -rpcwallet=words listunspent 1 1 | tr -d ' \n' | sed 's/},{/}\n{/g' | grep '"amount":5\.00000000' \
      | sed -n 's/.*"txid":"\([0-9a-f]*\)","vout":\([0-9]*\),.*/{"txid":"\1","vout":\2}/p' | tr '\n' ',' | sed 's/,$//')
    t=$(cli -rpcwallet=words -named sendall recipients="[\"$back\"]" inputs="[$coins]" \
      | sed -n 's/^ *"txid": "\([0-9a-f]*\)".*/\1/p')
    ok "$w: one payment with all kinds of coins" "$(inputs "$t")" "$count"
    mine 1
    ok "$w: the payment is in a block" "$(confirmations words "$t")" 1
  fi
done

before="$(cli getbestblockhash) $(cli -rpcwallet=words getbalance) $(cli -rpcwallet=old getbalance)"
stop
start 2 "-wallet=words -wallet=old"
ok "the same after a restart" "$(cli getbestblockhash) $(cli -rpcwallet=words getbalance) $(cli -rpcwallet=old getbalance)" "$before"
ok "all blocks are checked again" "$(cli verifychain 4 0)" true

for w in old words; do
  cli -rpcwallet=$w encryptwallet "a password" > /dev/null
  cli -rpcwallet=$w walletpassphrase "a password" 600 > /dev/null
  q=$(cli -rpcwallet=$w getnewpqaddress)
  cli -rpcwallet=$w sendtoaddress "$q" 3 > /dev/null
  mine 1
  ok "$w: with a passphrase, 3 coins on a new Q address" "$(cli -rpcwallet=$w getreceivedbyaddress "$q")" 3.00000000
  cli -rpcwallet=$w walletlock > /dev/null
  ok "$w: locked, nothing can be spent" "$(cli -rpcwallet=$w sendtoaddress "$q" 1 | grep -c walletpassphrase)" 1
done
stop

start 3 "-wallet=words -wallet=old" 1
h=$(cli getblockcount); later; sleep 4
ok "locked wallets do not stake" "$(cli getblockcount)" "$h"
cli -rpcwallet=words walletpassphrase "a password" 6000 true > /dev/null
i=0
while [ $i -lt 120 ] && [ "$(cli getblockcount)" = "$h" ]; do
  i=$((i+1)); [ $((i % 5)) = 0 ] && later
  sleep 1
done
ok "unlocked for staking: the next block is a staked one" \
  "$(cli getblock "$(cli getblockhash $((h+1)))" | sed -n 's/^  "flags": "\(.*\)",*$/\1/p')" "proof-of-stake"
stop
ok "nothing bad in the log" "$(grep -iE "error|corrupt|assert" "$D/regtest/debug.log" | grep -vc "ErrorFile=")" 0

# An update: the data folder as the Windows program of 2.0.27 leaves it, and the same with a wallet file that Berkeley DB refuses.
# Both have to work as they are, without an option and without a question
for kind in usable refused; do
  D="$2/für $kind" # names of users have such letters too
  mkdir "$D"
  tar -xz -C "$D" < "$(dirname "$0")/../../test/functional/data/kotia-2.0.27-regtest.tar.gz"
  [ $kind = usable ] || mv "$D/wallet-bdb6.dat" "$D/regtest/wallet.dat"
  "$B/kotiad" $OPT -datadir="$D" -connect=0 -listen=0 -discover=0 -dnsseed=0 -staking=0 > "$D/out" 2>&1 &
  wait_for_node "$D/out"
  i=0
  while [ $i -lt 60 ] && [ "$(cli getblockcount) $(cli getbalance)" != "14 100299.99980000" ]; do i=$((i+1)); sleep 1; done
  ok "update, $kind wallet file: blocks, coins, coins on a Q address" \
    "$(cli getblockcount) $(cli getbalance) $(cli getreceivedbyaddress QbyQamWxiJjjwoEKkbVHJTxBY7FhZjrsDS)" \
    "14 100299.99980000 50.00000000"
  stop
  ok "update, $kind wallet file: old wallet files" "$(ls "$D/regtest" | grep -c '^wallet\.dat\.[0-9]*\.bak$')" \
    "$([ $kind = usable ] && echo 0 || echo 1)"
done

echo "$N checks, $BAD failed"
[ $BAD = 0 ]
