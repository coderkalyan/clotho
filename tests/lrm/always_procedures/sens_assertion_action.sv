// 9.2.2.2.1: an expression used only in the action block of an assertion is not
// in the list.
module top;
  int a, b, y;

  always_comb begin
    y = 0;
    assert (a < 100) y = b;
  end

  initial begin
    #1 b = 5;
    #1 $display("b changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
