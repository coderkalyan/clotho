// A character of a string is a byte, not a string of length 1.
module t;
  string s, u;
  initial begin
    s = "bc";
    $display("%0d", s[0] + 1);
    $display("%h", {s[1], s[0]});
    $display("%b", s[0] == "b");
    u = string'(s[1]);
    $display("[%s] %0d", u, u.len());
  end
endmodule
