// 16.6: static class properties and methods may be referenced.
module top;
  class C;
    static bit p;
    static function bit f(bit x);
      return !x;
    endfunction
  endclass

  bit clk;
  bit a;
  int n;
  bit [1:4] tp = 4'b1101;
  bit [1:4] ta = 4'b1000;

  cover property (@(posedge clk) C::p && C::f(a)) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      C::p = tp[n];
      a = ta[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
