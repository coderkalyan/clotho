// 6.16 (Table 6-9), 11.10.3: a concatenation of literals only is integral, and
// "" is then the 8-bit value zero.
module t;
  logic [15:0] r;
  initial begin
    r = {"H", ""};
    $display("%h", r);
  end
endmodule
