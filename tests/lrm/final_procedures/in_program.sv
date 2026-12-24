// A final procedure may be an item of a program. This program has no initial
// procedure, so it does not end the simulation; the module's $finish does.
program checks;
  int n = 3;

  final $display("program final n=%0d t=%0d", n, $time);
endprogram

module top;
  checks c();

  initial #5 $finish;
endmodule
