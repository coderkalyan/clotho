// 11.8.1: bit-selects and part-selects are unsigned, even a part-select of the
// entire signed vector.
module test;
  logic signed [7:0] m1 = -8'sd1;
  logic [15:0] r;
  initial begin
    r = m1[7:0];
    $display("m1[7:0] = %h", r);
    r = m1[0 +: 8];
    $display("m1[0 +: 8] = %h", r);
    r = m1[7];
    $display("m1[7] = %h", r);
  end
endmodule
