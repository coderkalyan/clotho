// 11.4.12: an unsized constant is legal inside an operand that is a larger
// expression. This is a ruling: the ban on unsized constants concerns whole
// operands. By Table 11-21 the sum has the size of the constant, at least 32
// bits, so it keeps the carry out of a.
module t;
  logic [7:0]  a = 8'hFF;
  logic [39:0] y;
  initial begin
    y = {a + 1};
    $display("%h", y);
  end
endmodule
