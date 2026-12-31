Translations
============

Kotia has no translation project of its own. The files in `src/qt/locale/` come from Bitcoin Core and Blackcoin More. Texts
that are new in Kotia, or that are different from those projects, are shown in English in every language.

### Writing code with translations
A text in the source that a user can see goes through `tr()` in Qt code, and through `_()` everywhere else:
```cpp
QToolBar *toolbar = addToolBar(tr("Tabs toolbar"));
```

`src/qt/locale/bitcoin_en.ts` is the source of all other translations. It is never edited by hand. These commands collect
the texts from the source files, they need `gettext` and the tool `lupdate` of Qt:
```sh
cd src/
make translate
```
