// 10.5: an initializer is no continuous assignment; the variable can be assigned
// later and does not follow the operands of its initializer.
module top;
  int a;
  int v = a + 1;
  initial begin
    #1 v = 3;
    a = 7;
    #1 $display("%0d", v);
  end
endmodule
