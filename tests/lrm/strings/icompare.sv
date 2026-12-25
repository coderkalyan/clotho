// icompare() orders like compare() but ignores the case of letters.
module t;
  string a, b, c, d, e;
  function string sign(int v);
    if (v < 0) return "negative";
    if (v > 0) return "positive";
    return "zero";
  endfunction
  initial begin
    a = "Hello";
    b = "hELLO";
    c = "a";
    d = "B";
    e = "HELL";
    $display("equal %s", sign(a.icompare(b)));
    $display("before %s", sign(c.icompare(d)));
    $display("after %s", sign(d.icompare(c)));
    $display("prefix %s", sign(e.icompare(b)));
  end
endmodule
