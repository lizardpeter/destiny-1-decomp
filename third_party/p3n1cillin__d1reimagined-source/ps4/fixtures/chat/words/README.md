# Chat word lists (German, French, Spanish, Portuguese, Italian, Polish, Dutch)

`de.txt`, `es.txt`, `fr.txt`, `it.txt`, `nl.txt`, `pl.txt`, `pt.txt` are the lists of the same names from
[List of Dirty, Naughty, Obscene, and Otherwise Bad Words](https://github.com/LDNOOBW/List-of-Dirty-Naughty-Obscene-and-Otherwise-Bad-Words)
by Shutterstock, Inc. and contributors, commit `5faf2ba42d7b1c0977169ec3611df25a3c08eb13`, licensed under
[Creative Commons Attribution 4.0 International](LICENSE.txt). Unchanged except for line endings. English is left to
the `rustrict` crate.

`d1-responder`'s chat (`chat.rs`) stars every entry as a whole word; swearing is never refused. Two files here are this
project's own (GPL-2.0-or-later):

* `allow.txt`: words that are everyday ones in one of the chat's languages (every list applies to every line), left as
  typed: neither the lists nor `rustrict` stars them. Add to the test `everyday_words_of_one_language_are_left_alone`.
* `refuse.txt`: slurs against people, threats and sexual content about people, in any language. The line is not sent.
  An entry written `=word` counts only with its accents, because without them it is an everyday word.
