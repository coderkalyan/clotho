// 11.6.1: + and - work on all bits of the expression, also beyond 64.
module test;
  logic [63:0]  ones = 64'hffff_ffff_ffff_ffff, one = 64'd1;
  logic [127:0] a = 128'h1_0000_0000_0000_0000, b = 128'd1;
  logic [64:0]  sum;
  initial begin
    sum = ones + one;
    $display("sum = %h", sum);
    $display("difference = %h", a - b);
  end
endmodule
