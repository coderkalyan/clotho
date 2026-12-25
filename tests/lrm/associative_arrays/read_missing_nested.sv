// 7.8.6: reading through a nonexistent outer entry allocates neither level, also
// when the element is an input argument.
module top;
  int m[string][int];
  int v;
  function automatic int pass(input int i);
    return i;
  endfunction
  initial begin
    m["a"][1] = 10;
    $display("value %0d", m["b"][1]);
    $display("num %0d exists %0d", m.num(), m.exists("b"));
    v = pass(m["c"][1]);
    $display("argument %0d", v);
    $display("num %0d exists %0d", m.num(), m.exists("c"));
  end
endmodule
