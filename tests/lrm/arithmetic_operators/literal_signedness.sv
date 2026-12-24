// 11.8.1: decimal numbers are signed; based numbers are unsigned unless their
// base has the s.
module test;
  int m8 = -8;
  initial begin
    $display("m8 < 0: %b", m8 < 0);
    $display("m8 < 'd0: %b", m8 < 'd0);
    $display("m8 < 'sd0: %b", m8 < 'sd0);
    $display("m8 < 32'h1: %b", m8 < 32'h1);
    $display("m8 < 32'sh1: %b", m8 < 32'sh1);
  end
endmodule
