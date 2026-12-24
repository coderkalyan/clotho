// 11.8.2, 6.12.1: an integral operand of a real operator is converted to real
// before the operator applies, and conversion takes its x and z bits as zero.
module test;
  real rone = 1.0;
  logic [3:0] x = 4'b10x1, z = 4'b10z1;
  initial begin
    $display("1.0 + 4'b10x1 = %0.1f", rone + x);
    $display("1.0 + 4'b10z1 = %0.1f", rone + z);
  end
endmodule
