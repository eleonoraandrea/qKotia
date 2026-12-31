# qKotia Android standalone — 2.0.29

APK per Android 9 o successivo, su dispositivi ARM a 64 bit. L'app si chiama
**qKotia** e usa il pacchetto `cash.kotia.standalone`; può convivere con il vecchio
WebWallet.

- [APK ARM64 per telefoni](releases/qKotia-2.0.29-android-arm64.apk)
- [APK x86-64 per emulatori](releases/qKotia-2.0.29-android-x86_64.apk)
- [Checksum SHA-256](releases/SHA256SUMS)

L'interfaccia è Qt 6.10.2. L'APK include `kotiad` e conserva chiavi, wallet e
blockchain nello spazio privato dell'app. Il collegamento tra interfaccia e
nodo passa per un socket Unix privato con controllo dello stesso UID e
autenticazione tramite cookie; il nodo non apre un server RPC TCP. Internet serve
alla sincronizzazione P2P e alla trasmissione delle transazioni. Le build di
rilascio bloccano schermate e anteprime recenti con `FLAG_SECURE`, disattivano i
backup Android e non chiedono permessi di archiviazione.

## Utilizzo

1. Installa l'APK e apri qKotia. Connettiti al Wi‑Fi per la prima
   sincronizzazione: il nodo conserva **l'intera blockchain**. qKotia 2.0.29
   non supporta la potatura dei blocchi. Il nodo prova subito
   `node1.kotia.cash` e `liteworlds.quest`, oltre a cercare altri peer P2P.
2. Crea un wallet con passphrase, ripristina le 12 parole di un wallet
   compatibile oppure importa un backup SQLite. Salva le parole e il backup
   fuori dal telefono: disinstallare l'app o cancellarne i dati elimina
   anche il wallet locale.
3. Usa **Ricevi** per creare un indirizzo classico o Q e mostrarne il QR.
   **Invia** mostra importo e commissione prima della firma. La scheda
   **Wallet** mostra saldo e ultimi 20 movimenti.
4. Da **Impost.** puoi esportare un backup, mostrare le parole, cifrare un
   wallet importato, oppure attivare lo staking per 15 minuti con la
   passphrase. Lo staking richiede un wallet cifrato, fondi idonei e il nodo
   sincronizzato.
5. Con Home o Indietro dalla schermata principale, il nodo può continuare a
   sincronizzare in background. La notifica del nodo riapre il wallet.
   Usa **Chiudi wallet e nodo** per arrestarlo e salvare lo stato prima di uscire.
   Android può comunque sospendere l'app, anche al raggiungimento del limite
   di tempo per la sincronizzazione in background; riaprila per riprendere.

Il backup supportato è il `wallet.dat` SQLite di qKotia 2.0.29, non un file
Berkeley DB. Le parole di qKotia 2.0.27 non ricreano lo stesso wallet in
2.0.29; non usare il ripristino da parole su wallet di quella versione.

## Verifica

Su emulatore Android 15, in regtest, sono stati verificati creazione di un
wallet cifrato, ricezione classica e Q con QR, invio con anteprima e commissione,
conferma in blocco e cronologia, transazione firmata con input classico e Q,
recupero dalle 12 parole (inclusi indirizzo Q e saldo), esportazione e
importazione SQLite tramite il selettore Android, importazione di un backup non
cifrato e cifratura dalla GUI, riapertura e chiusura pulita. Lo staking è stato
attivato e fermato dalla GUI e ha prodotto un blocco di prova con ricompensa di
20 KOT; il saldo in stake è mostrato a parte.

Su emulatore Android 9 (API 28) sono stati verificati avvio del nodo, creazione
di un wallet cifrato, indirizzo Q con QR, chiusura pulita e avvio mainnet
dell'APK firmato. Sono stati provati anche l'arresto del solo processo dell'app
(il nodo riceve `SIGTERM` e non resta orfano) e gli APK mainnet firmati con
collegamento ai peer. La verifica ARM64 è avvenuta tramite traduzione nel
medesimo emulatore; restano da verificare un telefono ARM64 fisico e una
sincronizzazione mainnet completa.

## Compilazione

Il codice in `core/` deriva da qKotia `main`, commit
`2086d980abf87c68c829c30f7977e8b95a865bf1`. Le modifiche Android sono limitate a:
RPC su socket Unix, `PR_SET_PDEATHSIG` nel nodo, staking automatico disattivato
all'avvio del wallet (lo avvia la GUI per una sessione di 15 minuti) e intervalli
più brevi di scrittura dell'indice e dello stato della catena, così un arresto
improvviso di Android non fa perdere troppo progresso di sincronizzazione.

Servono Linux x86-64, un JDK 17,
CMake, Ninja, GNU Make e autotools, SDK Android 35 con Build Tools 35.0.0,
NDK r27c, Qt 6.10.2 per Linux (`gcc_64`) e Qt Android per l'ABI di destinazione.

```bash
export JAVA_HOME=/percorso/jdk-17
export ANDROID_HOME=/percorso/android-sdk
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/27.2.12479018"
export QT_ROOT=/percorso/Qt/6.10.2
bash build-core.sh arm64-v8a
bash build-apk.sh arm64-v8a
```

Il secondo comando stampa il percorso dell'APK non firmato. Allinealo con
`zipalign -P 16 -f 4` e firmalo con `apksigner` e un keystore Android.
Usa lo stesso certificato per gli aggiornamenti di un APK già installato.

Per test locali senza fondi reali:

```bash
bash build-core.sh x86_64
bash build-apk.sh x86_64 regtest
```

Il build di prova ha un ID separato, `cash.kotia.standalone.regtest`.
Le licenze del Core sono in [`core/COPYING`](core/COPYING). La GUI usa
le librerie Qt dinamiche e la libreria QR di Project Nayuki (MIT); il suo
codice è scaricato da CMake e l'avviso di licenza è in
[`app/third_party/qrcodegen-LICENSE.txt`](app/third_party/qrcodegen-LICENSE.txt).
