// 6.8: a static class handle can be initialized by calling new.
module top;
  class Box;
    int v;
    function new(int x);
      v = x;
    endfunction
  endclass
  Box b = new(7);
  initial $display("%0d", b.v);
endmodule
