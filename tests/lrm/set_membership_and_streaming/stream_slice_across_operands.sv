// 11.4.14: operands are concatenated first; the whole stream is then sliced and re-ordered.
module top;
  logic [3:0] a = 4'hA;
  logic [7:0] b = 8'hBC;
  logic [3:0] c = 4'hD;
  logic [15:0] r;
  initial begin
    r = {<<8{a, b, c}};
    $display("%h", r);
  end
endmodule
