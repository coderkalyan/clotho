// 11.4.3, Table 11-4: anything to the power zero is 1, zero included.
module test;
  logic signed [7:0] zero = 8'sd0, five = 8'sd5, m3 = -8'sd3;
  initial begin
    $display("0 ** 0 = %0d", zero ** zero);
    $display("5 ** 0 = %0d", five ** zero);
    $display("-3 ** 0 = %0d", m3 ** zero);
  end
endmodule
