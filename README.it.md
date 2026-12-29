# <a href="https://github.com/mdrzn/bloodify-windows/releases"><img align="right" height="20" src="https://img.shields.io/github/downloads/mdrzn/bloodify-windows/total?color=2ea44f" alt="Download delle release"></a> <a href="README.it.md" title="Italiano"><img align="right" width="22" height="22" src="https://github.githubassets.com/images/icons/emoji/unicode/1f1ee-1f1f9.png?v8" alt="IT"></a><a href="README.md" title="English"><img align="right" width="22" height="22" src="https://github.githubassets.com/images/icons/emoji/unicode/1f1ec-1f1e7.png?v8" alt="EN"></a>&nbsp; Bloodify for Windows

[**Scarica la preview per Windows x64 (3,41 MiB)**](https://github.com/mdrzn/bloodify-windows/releases/download/v0.1.0-preview.4/Bloodify-Windows-0.1.0-preview.4-x64.zip) · [Note di rilascio e checksum](https://github.com/mdrzn/bloodify-windows/releases/tag/v0.1.0-preview.4) · [App originale per Mac](https://github.com/awesamarth/bloodify)

Questo progetto porta su Windows [Bloodify di Samarth](https://github.com/awesamarth/bloodify/tree/cbca4f549961171485ee5fec2ccff5d5eca50275), un lettore Spotify scritto in [Blood](https://github.com/anomalyco/blood). È un port indipendente. L’interfaccia usa Direct3D 12 e DirectWrite. L’audio raggiunge il dispositivo di uscita di Windows tramite WASAPI.

![Bloodify su Windows con i brani preferiti, i comandi di riproduzione e il pannello Now Playing](docs/windows-library.png)

### Novità in questo ramo

Il download in alto è ancora la Preview 4. Questo ramo integra le modifiche di [Bloodify 0.2.4](https://github.com/awesamarth/bloodify/releases/tag/v0.2.4) e la [correzione successiva che riduce l’uso della CPU durante le richieste a Spotify](https://github.com/awesamarth/bloodify/commit/cbca4f549961171485ee5fec2ccff5d5eca50275).

Premi **Ctrl+L** e inizia a scrivere. Puoi filtrare per brani, artisti, album, playlist e podcast. La pagina di un artista mostra ascoltatori mensili, biografia e brani che ti piacciono, quando disponibili. Trovi i crediti nel menu del brano e tutte le scorciatoie premendo **?**.

Puoi impostare la riproduzione casuale per ogni playlist, album o artista. In una playlist in ordine normale, il pulsante Precedente risale di una riga. Il lettore tiene in memoria meno dati già presenti sul disco e conserva la lettura anticipata opzionale per la forma d’onda.

#### Passaggio tra versioni Windows

Questo port e la beta Windows di Samarth usano entrambi `%LOCALAPPDATA%\Bloodify`. Chiudi entrambe le app e fai una copia privata della cartella prima di passare da una versione all’altra. Una versione può sovrascrivere le impostazioni e la coda dell’altra. La copia contiene anche i dati di accesso.

## Primi passi

1. Estrai l'intero ZIP in una cartella. Tieni i font e le icone accanto a `Bloodify.exe`.
2. Esegui `Bloodify.exe`. Questa preview non è firmata. La pagina di download include un checksum SHA-256.
3. Scegli **Accedi con Spotify** e termina nel tuo browser. La riproduzione Spotify richiede Premium. Per la tua musica, scegli **Riproduci file locali** e aggiungi una cartella nelle Impostazioni.

Testato su **Windows 11 x64**, build 26100. Hai bisogno di un dispositivo grafico compatibile con Direct3D 12. La decodifica locale utilizza Windows Media Foundation. Non è richiesta l'installazione di Blood, WSL o dell'app desktop Spotify per il lettore integrato.

Bloodify è un client non ufficiale. Spotify può modificare i suoi servizi o limitare la riproduzione su alcuni account. Se puoi navigare nella tua libreria ma la riproduzione fallisce, vedi [l'impostazione opzionale di Spotify Soloist](soloist/README.md). Fornisci il binario Windows firmato di Spotify e la tua chiave Soloist. Soloist gestisce l'audio da solo, quindi l'equalizzatore integrato e i visualizzatori non sono disponibili su quella via di uscita.

## Ascolto su Windows

Premi **Ctrl+M** per mantenere un piccolo player sopra le altre finestre. Premi **Esc** per tornare alla libreria. Puoi anche nascondere la finestra con **Ctrl+Shift+M** e cliccare sull'icona nella barra delle applicazioni per riportarla. Fai clic destro su quell'icona per cambiare brani, mettere in pausa la riproduzione o impostare un timer di sospensione da 15, 30, 45 o 60 minuti.

<img src="docs/windows-mini.png" alt="Mini lettore in primo piano con copertina, titolo e comandi di riproduzione" width="492">

Trascina il nome Bloodify o lo spazio vuoto accanto a Cerca per spostare la finestra. Fai doppio clic su una di queste aree per massimizzare o ripristinarla.

La libreria, la playlist e la coda hanno le proprie barre di scorrimento trascinabili. Trascina una barra per scorrere, o trascina un brano tramite la sua riga per spostarlo. **Ctrl+K** cerca comandi, playlist e canzoni. **Ctrl+F** restringe la lista corrente.

Il lettore integrato include un equalizzatore a bande decadi, le parole quando disponibili e quattro visualizzatori Windows guidati dallo spettro audio e dall'onda. Premi **V** per aprire il visualizzatore e **N** per cicli tra Orbit, Trace, Columns e Bloom.

![L'equalizzatore a bande decadi e i suoi preset](docs/windows-eq.png)

*Queste schermate sono state generate dalla build di Windows con la libreria fittizia di Bloodify.*

## Riproduzione in Preview 4

Premi **Ctrl+,** per aprire Impostazioni. Puoi abilitare **Strumenti coda**, **Controlli media Windows** e **Cerca estesa** separatamente sotto **Personalizza**. Tutte e tre sono disattivate di default.

### Scegli un dispositivo audio

In **Impostazioni → Uscita audio**, scegli un dispositivo per il lettore integrato di Bloodify. Puoi tenere una riunione sui tuoi altoparlanti e ascoltare musica con un auricolare. Bloodify ricorda la tua scelta tra le avvio. **Predefinito Windows** segue nuovamente il sistema. Se un dispositivo selezionato sparisce, la riproduzione si ferma. Riconnettilo o scegli un altro output, poi premi Riproduci. Soloist gestisce il proprio audio.

### Lavora con una coda lunga

Bloodify ora salva la traccia in riproduzione e l'ordine delle voci rimanenti, inclusi spostamenti manuali e brani ripetuti. Puoi anche costruire una coda prima di premere Riproduci. Se chiudi il lettore per primo, le tue selezioni saranno ancora lì quando lo riapri. Attiva **Strumenti coda** e premi **Q** per cercare la coda per titolo, artista o album. La durata totale segue la tua ricerca.

- **Rimuovi ripetizioni** mantiene la prima occorrenza di ogni traccia imminente. Pulisci la ricerca prima per vedere l'azione. Le tue playlist rimangono invariate.
- **Annulla** ripristina l'ultima modifica della coda mentre la stessa traccia è in riproduzione.
- **History** elenca fino a 200 brani già riprodotti in questa sessione. Scegline uno per riascoltarlo prima del resto della coda.

![Il pannello Up next con ricerca coda e rimozione duplicati](docs/windows-queue.png)

### Controlla la riproduzione fuori dall'app

Attiva **Controlli media Windows** per usare il pannello media del sistema mentre Bloodify è minimizzato. Windows riceve il titolo della traccia, l'artista, l'album, l'immagine disponibile e la posizione di riproduzione. Questi dettagli possono apparire sullo schermo di blocco. Windows sceglie quale lettore riceve le chiavi dei media. Il pannello del sistema può richiedere un salto dove supportato.

### Trova un brano o passa a un punto preciso

**Ctrl+K** ora classifica tutti i titoli caricati, inclusi quelli corrispondenti esattamente verso la fine della libreria. Puoi anche digitare **Uscita audio** o **Personalizza** per aprire le impostazioni relative. Attiva **Ricerca estesa** per combinare parole di un artista, titolo e album. Inserisci un orario come `1:35` o `1:02:03` e premi Invio per saltare all'interno della traccia corrente.

## Personalizzazione

Clicca su **Impostazioni** sopra Home, poi scegli **Personalizza**. Una barra laterale compatta mostra solo l'ingranaggio. **Ctrl+,** apre le Impostazioni dalla tastiera. Le nuove opzioni partono da zero. L'aggiornamento mantiene le impostazioni che hai già scelto. **Ripristina predefiniti** ripristina il player originale e mantiene i tuoi segnalibri locali e gli orari delle liriche.

![Pagina di personalizzazione per Windows con il tema Mocha](docs/windows-customize.png)

### Riproduzione

- **Waveform seek bar** sposta i comandi a sinistra. Passa il puntatore sulla forma d’onda per vedere il tempo, fai clic per saltare a quel punto oppure trascina e rilascia. Attiva **Solid waveform** per unire le barre.
- **Waveform read-ahead** analizza in background l’audio già presente nel buffer di riproduzione. Il tempo indicato segue il puntatore e la posizione corrente resta visibile.
- **Waveform contrast** rende più evidente la differenza tra le parti a basso e alto volume. **Time remaining** mostra quanto manca alla fine del brano. Fai clic sull’ora a destra per alternare conto alla rovescia e durata totale.
- **Loop A–B** usa **B** tre volte per impostare l'inizio, impostare la fine e cancellare il loop. Lascia almeno mezzo secondo tra i punti. Cercare fuori dal loop lo cancella. Puoi anche usare **Ctrl+K**.
- **End-of-track timer** aggiunge **Stop after this track** al timer nell’area di notifica, alla tavolozza dei comandi e al menu contestuale del brano corrente. Ha la precedenza sulla ripetizione. Se scegli un altro brano, il timer si annulla.
- **Lyrics timing** regola i testi sincronizzati a passi di 100 ms. I valori positivi ritardano il testo. Fai clic sullo scostamento per azzerarlo per quel brano. La regolazione influenza anche il punto raggiunto facendo clic su una riga.

![Onda con la testina di riproduzione, orario al passaggio del mouse e conto alla rovescia per un file stereo locale](docs/windows-wave.png)

La forma d'onda utilizza i livelli audio reali. Per le tracce locali fino a un'ora di durata, un worker di background scansiona l'intero file. Per file più lunghi e la riproduzione nativa di Spotify, il player riempie normalmente la forma d'onda mentre ascolti. Le regioni non misurate rimangono piatte e ricercabili. Soloist non fornisce livelli audio, quindi la sua timeline rimane piatta.

Con l'avanzamento della lettura abilitato, il worker può scansionare il prossimo file locale dalla coda, soggetto allo stesso limite di un'ora. Per gli stream misura l'audio già bufferizzato per la riproduzione. Può anche utilizzare l'inizio della traccia che il player ha preparato per la riproduzione senza interruzioni.

Il player nativo può estendere il suo buffer con dati già presenti nella sua cache locale, fino a una finestra di 12 MiB. Quanto in anticipo puoi vedere dipende dal buffering, dalla bitrate e da ciò che è nella cache. Una prima ascolto e ricerche lunghe possono lasciare ancora spazi vuoti. L'avanzamento della lettura utilizza CPU e memoria extra e non modifica il buffering di rete né effettua richieste per l'analisi audio.

Quando riproduci una traccia di Spotify, Bloodify mostra immediatamente le parti che ha misurato in precedenza e continua a riempire gli spazi vuoti. Ricorda i livelli fino a 64 tracce recenti nella memoria. Disattivare la forma d'onda, disconnettersi o uscire li cancella. Questa funzione non effettua richieste audio aggiuntive.

### Biblioteca

- **Segnaposto locali** aggiunge un'azione con il tasto destro per le tracce selezionate. Apri **Segnaposti** nella barra laterale o premi **Ctrl+5**. Questi elementi sono salvati nel profilo Windows, indipendentemente dai like e dalle playlist di Spotify.
- **Controlla duplicati** rileva selezioni ripetute e la membership nota nelle playlist. Un batch misto chiede prima di aggiungere solo le nuove tracce. Il controllo è limitato alle righe caricate e ai risultati di membership disponibili.
- **Copia tracce selezionate** mette i link delle tracce Spotify negli appunti con **Ctrl+C**. **Ctrl+Shift+C** copia artisti e titoli, incluse le tracce locali. I link non includono mai percorsi di file locali.

### Aspetto

Scegli Sangue, Menta, Nord, Mocca, Ambra o Mono. Puoi sovrascrivere l'accento con un colore esadecimale brillante come `#72E4B7`. Cancella il campo per usare di nuovo il colore del tema. Altri switch riducono l'altezza della riga, nascondono l'immagine della riga, cambiano i titoli in Geist, tingono il player dal disco attuale o ingrandiscono l'immagine nella riproduzione fluttuante.

Queste sono funzionalità native di Windows ispirate a [Spotifast](https://spotifast.rocks/using-spotifast/), [Spicetify extensions](https://spicetify.app/docs/customization/extensions) e [Waveform Seekbar](https://github.com/Konsl/spicetify-extensions/tree/main/playback-bar-waveform). Bloodify non carica temi CSS Spotify né estensioni JavaScript.

## Scorciatoie da tastiera

| Tasti | Azione |
| --- | --- |
| Spazio | Riproduci o pausa |
| Ctrl + ← / → | Cancello o prossima traccia |
| ← / → | Vai avanti di cinque secondi |
| Ctrl + ↑ / ↓ | Regola il volume |
| Ctrl + M / Esc | Apri o chiudi il player fluttuante |
| Ctrl + Shift + M | Nascondi nella barra delle applicazioni |
| Ctrl + K | Comandi, playlist e canzoni |
| Ctrl + L o / | Cerca |
| Ctrl + F | Trova nell'elenco corrente |
| Ctrl + 1 / 3 / 4 | Inizio, Canzoni gradite, Su questo PC |
| L / Q / E / P | Testo, coda, equalizzatore, Ora in riproduzione |
| S / R / M | Mix, ripeti, silenzio |
| V / N / F11 | Apri o chiudi le visualizzazioni, cambia la visualizzazione, attiva/disattiva lo schermo intero |
| Ctrl + N | Crea una playlist |
| Ctrl + Z / Ctrl + Shift + Z | Annulla o ripeti |
| Ctrl + plus / minus / 0 | Ingrandisci, rimpicciolisci, reimpostati |
| Ctrl + comma | Impostazioni |

## Misurazioni

| Anteprima Windows x64 4 | Risultato |
| --- | ---: |
| Portable ZIP con font, avvisi e helper di installazione opzionale | 3.41 MiB |
| Bloodify.exe | 6.47 MiB |
| Avvio dell'app fino all'inizializzazione della finestra, mediana | 190.5 ms |
| Inizializzazione più veloce e più lenta della finestra | 174–292 ms |
| Set di lavoro a 2.2 secondi, mediana | 130 MiB |

Misurato su un Intel Core i7-14700 con Windows 11 x64. Lo [script di misurazione](windows/measure.ps1) esegue il punto di ingresso offline di Bloodify in modalità release. Utilizza una finestra nascosta inizialmente dimensionata a 1280 × 820 unità logiche, una cartella di stato fresca per ogni processo e una libreria fittizia di 5.000 canzoni. La tabella copre [dieci esecuzioni](windows/measurements.csv) dopo un riscaldamento.

L'orologio di avvio inizia all'interno dell'applicazione e si ferma dopo l'inizializzazione della finestra e dei font. La creazione del processo, il login Spotify, le richieste di rete e il tempo fino al primo audio sono fuori da questa misurazione. Il campione di memoria include l'interfaccia utente Windows e la libreria offline con la riproduzione fermata. I risultati live variano in base alle copertine, alla risoluzione dello schermo e alla dimensione della tua libreria.

Un [test di riproduzione di un'ora](windows/playback.csv) ciclico ha attraversato quattro file WAV silenziosi da tre secondi con uscita simulata. Il player ha registrato 1.199 transizioni, zero errori di riproduzione e un set di lavoro di 145–146 MiB a intervalli di un minuto. Questo test controlla le transizioni della coda e l'uso della memoria. Non misura lo streaming Spotify o i gap udibili.

## Dati locali

Windows protegge il login salvato con DPAPI per l'utente Windows corrente. I file risiedono sotto `%LOCALAPPDATA%\Bloodify`. L'app salva impostazioni, stato della libreria e coda lì, con copertine e dati delle tracce sotto `cache`. La cache delle tracce integrata ha un budget di 500 MB.

Per rimuovere l'app, disconnettersi in Impostazioni, chiudere Bloodify dalla barra delle applicazioni, poi eliminare la cartella estratta e la cartella dei dati locali. Se hai installato Soloist, [rimuovi la sua chiave salvata e i dati](soloist/README.md) prima.

## Compilazione dai sorgenti

Usa [Blood 0.0.23 per Windows x64](https://github.com/anomalyco/blood/releases/tag/v0.0.23), Git, LLVM Clang e gli strumenti di compilazione MSVC con un Windows SDK. Esegui questi comandi in PowerShell dalla radice del repository con `blood.exe` nel tuo PATH.

```powershell
$env:BLOOD_CC = 'C:\Program Files\LLVM\bin\clang.exe'
.\windows\build.ps1 -Test
.\out\Bloodify-Windows\Bloodify.exe
```

Il build legge le revisioni delle dipendenze da `package.lock`. Usa `-Offline` una volta che sono cacheate. Esegui `.\windows\measure.ps1` per le misurazioni di avvio. Le [verifiche audio](sound/README.md) e [servizio Windows](librespot/win/README.md) hanno istruzioni separate.

Per una verifica del trasporto Windows, esegui `.\windows\test-transport.ps1`. Registra una sessione temporanea su una finestra di test nascosta e invia comandi alle sue callback. Per esercitare la riproduzione per un'ora, esegui i comandi seguenti dalla radice del repository con Python 3 installato. Il test crea un profilo temporaneo con quattro file WAV silenziosi, cicla attraverso di essi usando un output simulato e controlla i conteggi di transizione, lo storico e la coda salvata.

```powershell
blood build --release bloodify.fake.main -o out\DisplayTest.exe
python windows\test-playback.py out\DisplayTest.exe --seconds 3600
```

## Crediti e supporto

[Samarth](https://github.com/awesamarth) ha creato Bloodify per macOS. [mdrzn](https://github.com/mdrzn) mantiene questa porta Windows indipendentemente. Vedi la [licenza MIT](LICENSE) e i [credit dei componenti](NOTICE). Spotify è un marchio registrato di Spotify AB. Questo progetto non è affiliato con Spotify.

Per favore [segnala problemi Windows qui](https://github.com/mdrzn/bloodify-windows/issues) con il tuo build Windows e le fasi per riprodurre il problema. Tieni fuori dalle informazioni sull'account, URL callback, chiavi e token.
