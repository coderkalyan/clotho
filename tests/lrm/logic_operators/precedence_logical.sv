// 11.3.2, Table 11-2, 11.4.7: &, ^, |, &&, ||, ?: and -> bind in that order,
// tightest first.
module t;
  logic a0 = 1'b0, a1 = 1'b1;
  logic [3:0] n2 = 4'd2, n3 = 4'd3, r;
  initial begin
    r = a1 ^ a1 & a0;
    $display("1 ^ 1 & 0: %0d", r);
    r = a1 | a1 ^ a1;
    $display("1 | 1 ^ 1: %0d", r);
    r = a0 && a0 | a1;
    $display("0 && 0 | 1: %0d", r);
    r = a1 || a0 && a0;
    $display("1 || 0 && 0: %0d", r);
    r = a1 || a0 ? n2 : n3;
    $display("1 || 0 ? 2 : 3: %0d", r);
    r = a0 -> a1 && a0;
    $display("0 -> 1 && 0: %0d", r);
    r = a0 -> a1 ? a0 : a0;
    $display("0 -> 1 ? 0 : 0: %0d", r);
    r = a1 ? a1 : a1 -> a0;
    $display("1 ? 1 : 1 -> 0: %0d", r);
    r = a1 ? a1 -> a0 : a1;
    $display("1 ? 1 -> 0 : 1: %0d", r);
  end
endmodule
