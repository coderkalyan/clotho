// compare() is negative, zero or positive as strcmp is. Only the sign of a
// nonzero result is defined.
module t;
  string a, b, c, d;
  function string sign(int v);
    if (v < 0) return "negative";
    if (v > 0) return "positive";
    return "zero";
  endfunction
  initial begin
    a = "abc";
    b = "abd";
    c = "ab";
    d = "ABD";
    $display("equal %s", sign(a.compare("abc")));
    $display("before %s", sign(a.compare(b)));
    $display("after %s", sign(b.compare(a)));
    $display("prefix %s", sign(c.compare(a)));
    $display("case %s", sign(a.compare(d)));
  end
endmodule
