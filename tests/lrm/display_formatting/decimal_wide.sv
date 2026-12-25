// Decimal conversion and sizing of a vector wider than 64 bits: the largest
// 100-bit value has 31 digits.
module top;
  logic [99:0] v;
  initial begin
    v = '1;
    $display(":%d:", v);
    v = 100'd5;
    $display(":%d:", v);
  end
endmodule
