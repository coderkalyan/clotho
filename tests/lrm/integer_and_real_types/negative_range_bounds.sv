// 6.9.1: a bound may be negative; [-1:4] and [2:-3] both have 6 bits.
module top;
  logic [-1:4] a;
  logic [2:-3] d;
  initial begin
    a = 6'b101000;
    d = 6'b000101;
    $display("ascending %0d: %b %b %b", $bits(a), a[-1], a[0], a[1]);
    $display("descending %0d: %b %b %b", $bits(d), d[-3], d[-2], d[-1]);
  end
endmodule
