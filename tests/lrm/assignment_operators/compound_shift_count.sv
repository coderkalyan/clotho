// 11.4.1, Table 11-21: a shift count is self-determined, so the 4-bit sum 15 + 2 wraps to 1.
module top;
  logic [15:0] w;
  logic [3:0] b, c;
  initial begin
    w = 1;
    b = 15;
    c = 2;
    w <<= b + c;
    $display("w=%0d", w);
  end
endmodule
