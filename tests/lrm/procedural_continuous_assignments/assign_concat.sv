// 10.6, 10.6.1: the target may be a concatenation of variables. Its total width is the
// context of the right-hand side, so the carry is kept. Both operands are followed.
module top;
  logic [3:0] a = 4'd9;
  logic [3:0] b = 4'd8;
  logic carry;
  logic [3:0] sum;

  initial begin
    assign {carry, sum} = a + b;
    #1 $display("9 + 8: %b %0d", carry, sum);
    a = 4'd3;
    #1 $display("3 + 8: %b %0d", carry, sum);
    b = 4'd15;
    #1 $display("3 + 15: %b %0d", carry, sum);
  end
endmodule
