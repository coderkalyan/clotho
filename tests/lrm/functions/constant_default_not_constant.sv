// 13.4.3: any default argument value of a constant function shall be a constant
// expression, also one the call does not use. Function and call are on one line,
// as either may be reported.
module top;
  int v = 3;

  function int f(int a = v); return a; endfunction localparam int P = f(1);

  initial $display("done");
endmodule
