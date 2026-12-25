module t;
  string s = "AB";
  byte c;
  assign c = s[0];
  initial #1 $display("%h", c);
endmodule
