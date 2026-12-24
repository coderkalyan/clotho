// 16.4, 4.4.2.9: a final action can have input arguments and write its automatic variables.
module top;
  class Box; int v; endclass
  Box box = new;
  int n;
  function automatic void act(int v); int k; k = v + 1; $display("k=%0d n=%0d", k, n); endfunction initial a1: assert final (0) else act(5);
  initial #1 $finish;
endmodule
