// 12.7.3: a string is iterated as an array of bytes indexed from 0 to N-1.
module t;
  string s;

  initial begin
    s = "abc";
    foreach (s[i]) $display("%0d %c", i, s[i]);
  end
endmodule
