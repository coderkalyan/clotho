// 6.11, 11.4: operators on 2-state operands keep the width and sign of the operands, as
// they do for 4-state ones.
module top;
  bit [7:0] a, b;
  int i, j;
  initial begin
    a = 8'd200;
    b = 8'd7;
    $display("arithmetic %0d %0d %0d %0d %0d", a + b, a - b, a * b, a / b, a % b);
    $display("bitwise %0d %0d %0d %0d", a & b, a | b, a ^ b, ~a);
    $display("shift %0d %0d", a << 2, a >> 2);
    $display("relational %0d %0d", a < b, a >= b);
    $display("reduction and logical %0d %0d %0d %0d", &a, |a, ^a, a && b);
    $display("concatenation %0d %0d", {a, b}, {2{b}});
    i = -40;
    j = 3;
    $display("signed %0d %0d %0d", i / j, i % j, i >>> 1);
    $display("signed relational %0d %0d", i < j, i < 0);
  end
endmodule
