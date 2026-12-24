// 13.4.3: a constant function shall not call a function that is not constant, here
// g. All is on one line, as g, f or the call of f may be reported.
module top;
  int v = 3;

  function int g(); return v; endfunction function int f(); return g(); endfunction localparam int P = f();

  initial $display("done");
endmodule
