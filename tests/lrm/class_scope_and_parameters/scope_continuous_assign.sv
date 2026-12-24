// 8.23: a continuous assignment that reads a scoped static property follows it.
class C;
  static int n = 1;
endclass

module t;
  int w;
  assign w = C::n + 100;
  initial begin
    #1 $display("%0d", w);
    C::n = 4;
    #1 $display("%0d", w);
  end
endmodule
