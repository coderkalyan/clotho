// == and != compare the whole contents; either operand may be a literal.
module t;
  string a, b, c, d;
  initial begin
    a = "abc";
    b = "abd";
    c = "ab";
    d = {c, "c"};
    $display("same %b %b", a == d, a != d);
    $display("other %b %b", a == b, a != b);
    $display("prefix %b %b", a == c, c == a);
    $display("literal %b %b", a == "abc", "abc" != a);
  end
endmodule
