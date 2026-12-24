// 11.8.2, 6.12.1: an integral operand is converted to real with its full value,
// above the signed 64-bit range and above 64 bits.
module test;
  real rzero = 0.0;
  logic [63:0] u64 = 64'h8000_0000_0000_0000;
  logic [99:0] u100 = 100'h40_0000_0000_0000_0000;
  initial begin
    $display("2 ** 63 in 64 bits = %0.1f", rzero + u64);
    $display("2 ** 70 in 100 bits = %0.1f", rzero + u100);
  end
endmodule
