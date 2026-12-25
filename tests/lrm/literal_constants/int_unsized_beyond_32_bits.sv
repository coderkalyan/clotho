// 5.7.1: an unsized literal has at least 32 bits, and as many more as its value
// needs, including a sign bit if it is signed.
module t;
  longint v;
  initial begin
    v = 2147483648;
    $display("2**31 %0d", v);
    v = -2147483648;
    $display("-2**31 %0d", v);
    v = 4294967296;
    $display("2**32 %0d", v);
    $display("-2**31 is negative %b", -2147483648 < 0);
    v = 'h7_0000_0000;
    $display("hex %h", v);
    $display("widths %b %b %b", $bits(1) >= 32, $bits(4294967296) >= 34,
             $bits('h7_0000_0000) >= 35);
  end
endmodule
