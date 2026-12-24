// 7.8.7: assigning to an element of a nonexistent associative array element
// allocates both levels.
module top;
  int m[string][int];
  initial begin
    m["a"][5] = 1;
    m["a"][6] = 2;
    m["b"][5] = 3;
    $display("outer %0d", m.num());
    $display("inner %0d %0d", m["a"].num(), m["b"].num());
    $display("values %0d %0d %0d", m["a"][5], m["a"][6], m["b"][5]);
    m["a"].delete(5);
    $display("inner %0d %0d", m["a"].num(), m["b"].num());
  end
endmodule
