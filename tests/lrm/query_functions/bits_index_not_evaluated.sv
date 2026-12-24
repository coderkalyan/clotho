// 20.6.2: $bits does not evaluate its operand, so naming an element that does
// not exist reads nothing and gives no warning.
module top;
  int         d[];
  logic [6:0] aa[int];
  initial begin
    $display("dynamic array element %0d", $bits(d[3]));
    $display("associative array element %0d", $bits(aa[5]));
  end
endmodule
