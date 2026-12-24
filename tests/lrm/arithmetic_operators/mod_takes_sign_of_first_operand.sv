// 11.4.3: the result of a modulus takes the sign of the first operand.
module test;
  logic signed [7:0] p7 = 8'sd7, m7 = -8'sd7, p3 = 8'sd3, m3 = -8'sd3;
  initial begin
    $display("-7 %% 3 = %0d", m7 % p3);
    $display("7 %% -3 = %0d", p7 % m3);
    $display("-7 %% -3 = %0d", m7 % m3);
  end
endmodule
