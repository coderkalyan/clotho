// The relational operators use lexicographic order, not length or magnitude.
module t;
  string a, b, c, d;
  initial begin
    a = "abc";
    b = "b";
    c = "ab";
    d = "abc";
    $display("shorter but later: %b %b", b < a, b > a);
    $display("prefix: %b %b", c < a, c >= a);
    $display("equal: %b %b %b %b", a < d, a <= d, a > d, a >= d);
    $display("different: %b %b %b", a <= b, b <= a, b >= a);
    $display("literal: %b %b", b > "abc", "abc" > b);
  end
endmodule
