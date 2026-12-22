;;; make_emacs_fixtures.el --- Write the emacs_*.org fixtures  -*- lexical-binding: t; -*-

;; Edits items with org's own commands, so the fixtures hold what Emacs really
;; writes. Run it from the repo root, and only to add or change a fixture:
;;
;;   emacs -Q --batch -l tests/fixtures/make_emacs_fixtures.el
;;
;; Last run with org 9.8.6; add -L <dir> to use an org other than Emacs's own.

(require 'org)

(defconst fixture-dir (file-name-directory load-file-name))

(defun at-time (time function)
  "Call FUNCTION as if it were TIME, so every run writes the same dates."
  (let ((now (org-time-string-to-time time)))
    (cl-letf (((symbol-function 'current-time) (lambda () now)))
      (funcall function))))

(defun set-state (time state)
  "Change the item's keyword to STATE at TIME, with the log entry org adds."
  (at-time time (lambda ()
                  (goto-char (point-min))
                  (re-search-forward "^\\* ")
                  (org-todo state)
                  ;; Org does this after the command, which batch never ends.
                  (when (memq 'org-add-log-note post-command-hook)
                    (org-add-log-note)))))

(defun make-fixture (name source coding edit)
  "Open fixture SOURCE, call EDIT in it and save the result as NAME."
  (with-temp-buffer
    (let ((coding-system-for-read 'utf-8-unix))
      (insert-file-contents (expand-file-name source fixture-dir)))
    (org-mode)
    (goto-char (point-min))
    (re-search-forward "^\\* ")
    (funcall edit)
    ;; Saving an org buffer ends the last line; `write-region' doesn't.
    (goto-char (point-max))
    (unless (bolp) (insert "\n"))
    (let ((coding-system-for-write coding))
      (write-region nil nil (expand-file-name name fixture-dir)))))

(defun make-repeating ()
  "Give the item a description and a weekly repeater, and do it twice."
  (save-excursion
    (goto-char (point-max))
    (insert "- Two litres.\n"))
  (org-schedule nil "<2026-12-21 Mon +1w>")
  (set-state "2026-12-21 Mon 08:30" "DONE")
  (set-state "2026-12-28 Mon 09:05" "DONE"))

;; Tags, and DONE with a CLOSED time.
(make-fixture "emacs_done.org" "todo_full.org" 'utf-8-unix
              (lambda ()
                (org-set-tags '("auth" "@work"))
                (let ((org-log-done 'time))
                  (set-state "2026-12-21 Mon 11:15" "DONE"))))

;; A repeating item done twice. By default, org logs right below the drawer.
(make-fixture "emacs_repeat.org" "todo_minimal.org" 'utf-8-unix
              #'make-repeating)

;; The same, logged into a drawer.
(make-fixture "emacs_logbook.org" "todo_minimal.org" 'utf-8-unix
              (lambda ()
                (let ((org-log-into-drawer t))
                  (make-repeating))))

;; Done once, then a note added (C-c C-z). The description is indented and
;; starts with a blank line; org logs between the two.
(make-fixture "emacs_note.org" "todo_minimal.org" 'utf-8-unix
              (lambda ()
                (save-excursion
                  (goto-char (point-max))
                  (insert "\n  Two litres.\n"))
                (org-schedule nil "<2026-12-21 Mon +1w>")
                (set-state "2026-12-21 Mon 08:30" "DONE")
                (at-time "2026-12-22 Tue 12:00"
                         (lambda ()
                           (goto-char (point-min))
                           (re-search-forward "^\\* ")
                           (save-current-buffer
                             (org-add-log-setup 'note nil nil 'note)
                             (org-add-log-note)
                             (insert "Went to the corner shop.\n\nIt was open.")
                             (org-store-log-note))))))

;; Everything below the heading indented, and properties aligned differently.
(make-fixture "emacs_indented.org" "todo_full.org" 'utf-8-unix
              (lambda ()
                (let ((org-adapt-indentation t)
                      (org-property-format "%-14s %s"))
                  (org-indent-region (point-min) (point-max)))))

;; Saved with Windows line endings.
(make-fixture "emacs_crlf.org" "todo_full.org" 'utf-8-dos #'ignore)
