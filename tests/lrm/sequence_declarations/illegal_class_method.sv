// 16.6: an expression shall not reference a non-static class method.
module top;
  class C;
    function bit f(bit x);
      return !x;
    endfunction
  endclass

  bit clk;
  bit a;
  C h = new;

  cover property (@(posedge clk) h.f(a));
endmodule
