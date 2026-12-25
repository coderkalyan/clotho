// The parentheses of a method called without arguments are optional.
module t;
  string s, u;
  initial begin
    s = "abc";
    $display("%0d", s.len);
    u = s.toupper;
    $display("[%s]", u);
  end
endmodule
