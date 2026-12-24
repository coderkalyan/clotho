// 7.9.11, 10.9.1: literals nest to match the array's dimensions.
module top;
  int m[string][int];
  initial begin
    m = '{"a": '{1: 10, 2: 20}, "b": '{3: 30}};
    $display("num %0d %0d %0d", m.num(), m["a"].num(), m["b"].num());
    $display("values %0d %0d %0d", m["a"][1], m["a"][2], m["b"][3]);
  end
endmodule
