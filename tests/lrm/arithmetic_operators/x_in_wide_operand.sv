// 11.4.3: one x bit in any word of either wide operand makes the entire result
// x.
module test;
  logic [199:0] a = 200'd5, x150 = 200'd7, x199 = 200'd7;
  initial begin
    x150[150] = 1'bx;
    x199[199] = 1'bx;
    $display("a + x  %h", a + x199);
    $display("x - a  %h", x150 - a);
    $display("a * x  %h", a * x199);
    $display("x * a  %h", x150 * a);
    $display("x / a  %h", x150 / a);
    $display("a / x  %h", a / x199);
    $display("a %% x  %h", a % x199);
    $display("x %% a  %h", x150 % a);
    $display("x ** 2 %h", x150 ** 2);
    $display("-x     %h", -x199);
  end
endmodule
