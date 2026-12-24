// 24.3: a nested program without ports is implicitly instantiated once in each
// instance of its module, and a top-level program once, under their own names.
module m #(parameter int D = 1);
  program nested;
    initial #(D) $display("%m");
  endprogram
endmodule

module top;
  m #(1) u1();
  m #(2) u2();
endmodule

program t;
  initial #3 $display("%m");
endprogram
