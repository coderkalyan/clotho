// 11.8.2: the operands of a comparison take the larger of their two sizes and
// nothing from the expression around it.
module test;
  logic [3:0] a = 4'd15, b = 4'd1, zero = 4'd0, one = 4'd1;
  logic [4:0] w15 = 5'd15, w16 = 5'd16;
  logic [7:0] r;
  initial begin
    r = (a + b) == zero;
    $display("== 4 bits: %h", r);
    r = (a + b) == w16;
    $display("== 5 bits: %h", r);
    r = (a + b) < one;
    $display("< 4 bits: %h", r);
    r = (a + b) > w15;
    $display("> 5 bits: %h", r);
  end
endmodule
