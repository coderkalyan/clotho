module t;
  string s;
  initial begin
    s = "abc";
    s[0] <= "x";
  end
endmodule
