// 11.3, 11.3.1, 11.4.7: the logical operators accept real operands; only zero is
// false, so a value that would round to zero is true. The result on real operands
// is a single bit, which a concatenation accepts.
module t;
  real quarter = 0.25, zero = 0.0;
  logic one = 1'b1, low = 1'b0;
  initial begin
    $display("!0.25: %b", !quarter);
    $display("!0.0: %b", !zero);
    $display("0.25 && 1: %b", quarter && one);
    $display("0 || 0.0: %b", low || zero);
    $display("0.25 -> 0.0: %b", quarter -> zero);
    $display("0.25 <-> 1: %b", quarter <-> one);
    $display("{0.25 > 0.0, 0.25 && 0.25, !0.25}: %b", {quarter > zero, quarter && quarter, !quarter});
  end
endmodule
