// 11.3.6: the value has the width of the left-hand side, here 4 bits as a concatenation operand.
module top;
  logic [11:0] y;
  logic [3:0] n;
  initial begin
    y = {4'hf, (n = 8'h25)};
    $display("y=%h n=%h", y, n);
  end
endmodule
