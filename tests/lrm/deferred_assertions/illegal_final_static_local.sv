// 16.4, 4.4.2.9: a static local variable outlives the call, so a final action cannot write it.
module top;
  class Box; int v; endclass
  Box box = new;
  int n;
  function automatic void act(int v); static int k; k = v + 1; $display("k=%0d n=%0d", k, n); endfunction initial a1: assert final (0) else act(5);
  initial #1 $finish;
endmodule
