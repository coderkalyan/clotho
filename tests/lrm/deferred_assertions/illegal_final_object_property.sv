// 16.4, 4.4.2.9: a final action cannot write a property of an object.
module top;
  class Box; int v; endclass
  Box box = new;
  int n;
  function automatic void act(int v); int k; k = v + 1; box.v = k; endfunction initial a1: assert final (0) else act(5);
  initial #1 $finish;
endmodule
