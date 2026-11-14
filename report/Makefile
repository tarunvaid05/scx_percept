# make        -> report.pdf
# make todos  -> count of \todo{} marks still in the text (must be 0 to submit)
# make figs   -> regenerate figures from the latest eval CSV and logs
RESULTS ?= $(wildcard ../eval/results/*.csv)
LOGS    ?= $(lastword $(sort $(wildcard ../eval/results/logs/*)))

report.pdf: report.tex figs/latency_by_sched.png figs/tradeoff_t-hi-us.png figs/state_timeline.png
	latexmk -pdf -interaction=nonstopmode report.tex

figs/%.png:
	@echo "missing $@: run 'make figs' after an eval run" && exit 1

figs:
	python3 ../eval/plot.py $(lastword $(RESULTS)) figs $(LOGS)

todos:
	@grep -o '\\todo{' report.tex | wc -l

clean:
	latexmk -C report.tex; rm -f report.bib

.PHONY: figs todos clean
