// 13.4.3: a constant function shall not have an output argument. Function and call
// are on one line, as either may be reported.
module top;
  int v;

  function int f(output int o); o = 1; return 2; endfunction localparam int P = f(v);

  initial $display("done");
endmodule
