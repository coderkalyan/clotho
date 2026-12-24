// 11.7, 11.8.1: the operand of a sign cast is evaluated with its own sign;
// neither the cast nor the expression around it changes the operator inside.
module test;
  logic signed [7:0] m128 = 8'sh80, s2 = 8'sd2;
  logic        [7:0] uf0 = 8'hf0, u16 = 8'h10;
  logic        [15:0] u0 = 16'd0, r;
  logic signed [15:0] s0 = 16'sd0;
  initial begin
    r = u0 + $unsigned(m128 / s2);
    $display("$unsigned(-128 / 2) = %h", r);
    r = u0 + unsigned'(m128 / s2);
    $display("unsigned'(-128 / 2) = %h", r);
    r = s0 + $signed(uf0 / u16);
    $display("$signed(240 / 16) = %h", r);
    r = s0 + signed'(uf0 / u16);
    $display("signed'(240 / 16) = %h", r);
  end
endmodule
