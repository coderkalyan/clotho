// 11.3.2, 11.4.7, 11.4.11: ->, <-> and ?: associate right to left, and -> and <->
// share one precedence.
module t;
  logic a0 = 1'b0, a1 = 1'b1;
  logic [3:0] n2 = 4'd2, n3 = 4'd3, n4 = 4'd4, r;
  initial begin
    r = a0 -> a1 -> a0;
    $display("0 -> 1 -> 0: %0d", r);
    r = a0 -> a0 <-> a0;
    $display("0 -> 0 <-> 0: %0d", r);
    r = a0 <-> a0 -> a1;
    $display("0 <-> 0 -> 1: %0d", r);
    r = a1 ? n2 : a0 ? n3 : n4;
    $display("1 ? 2 : 0 ? 3 : 4: %0d", r);
    r = a1 ? a0 ? n2 : n3 : n4;
    $display("1 ? 0 ? 2 : 3 : 4: %0d", r);
  end
endmodule
