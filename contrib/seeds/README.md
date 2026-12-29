# Seeds

The addresses of the nodes that are compiled into the program (see [src/chainparamsseeds.h](/src/chainparamsseeds.h)). A node
asks them only if it knows no other node and the DNS seeds do not answer.

`nodes_main.txt` and `nodes_test.txt` are written by hand, one address with its port in each line. This command, called in
the folder `contrib/seeds`, puts them into the source:

```
python3 generate-seeds.py . > ../../src/chainparamsseeds.h
```

`makeseeds.py` is the tool of Bitcoin Core to choose nodes from the list of a DNS seeder. Kotia does not use it.
