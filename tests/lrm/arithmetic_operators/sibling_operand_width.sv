// 11.6.2, 11.8.2: every context-determined operand takes the size of the whole
// expression, through parentheses and from operands applied later.
module test;
  logic [3:0] a = 4'd15, b = 4'd1, two = 4'd2;
  logic [7:0] zero = 8'd0;
  initial begin
    $display("all 4 bits: %0d", (a + b) / two);
    $display("one of 8 bits: %0d", (a + b) / two + zero);
  end
endmodule
