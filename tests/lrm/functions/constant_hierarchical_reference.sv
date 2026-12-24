// 13.4.3: a constant function shall not contain a hierarchical reference, not even
// to a parameter. Function and call are on one line, as either may be reported.
module top;
  localparam int K = 4;

  function int f(); return top.K; endfunction localparam int P = f();

  initial $display("done");
endmodule
