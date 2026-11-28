savedcmd_netmak_test.mod := printf '%s\n'   netmak_test.o | awk '!x[$$0]++ { print("./"$$0) }' > netmak_test.mod
