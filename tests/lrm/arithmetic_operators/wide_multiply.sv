// 11.6.1: a multiplication assigned to something wide enough loses no bits.
module test;
  logic [63:0]  ones64 = '1;
  logic [191:0] ones192 = '1;
  logic [127:0] p128;
  logic [383:0] p384;
  initial begin
    p128 = ones64 * ones64;
    p384 = ones192 * ones192;
    $display("64 x 64 = %h", p128);
    $display("192 x 192 = %h", p384);
  end
endmodule
