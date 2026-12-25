// The expression around a cast changes neither the width nor the sign of the conversion inside it.
module top;
  logic [7:0] a = 100;
  logic [3:0] c = 15;
  int r;
  initial begin
    r = byte'(a + a);
    $display("type %0d", r);
    r = 4'(c + c);
    $display("size %0d", r);
    r = 4'(c) + 4'(c);
    $display("sum %0d", r);
  end
endmodule
