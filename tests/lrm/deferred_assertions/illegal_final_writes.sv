// 16.4, 4.4.2.9: no variable of the design can be written in the Postponed region.
module top;
  class Box; int v; endclass
  Box box = new;
  int n;
  function automatic void act(int v); int k; k = v + 1; n = k; endfunction initial a1: assert final (0) else act(5);
  initial #1 $finish;
endmodule
