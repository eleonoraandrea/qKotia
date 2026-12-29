# Seeds

The addresses of the nodes that are compiled into the program (see [src/chainparamsseeds.h](/src/chainparamsseeds.h)). A node
asks them only if it knows no other node and the entry nodes do not answer. The entry nodes are in the source by name (`vSeeds`
in [src/kernel/chainparams.cpp](/src/kernel/chainparams.cpp)). A node that starts for the first time connects to them.

`nodes_main.txt` and `nodes_test.txt` are written by hand, one address with its port in each line. This command, called in
the folder `contrib/seeds`, puts them into the source:

```
python3 generate-seeds.py . > ../../src/chainparamsseeds.h
```

`makeseeds.py` is the tool of Bitcoin Core to choose nodes from the list of a DNS seeder. Kotia does not use it.
