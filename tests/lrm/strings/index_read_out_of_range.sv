// Reading a character outside 0 to N-1 returns 0, by index and by getc.
module t;
  string s, e;
  int i;
  initial begin
    s = "abc";
    i = 3;
    $display("index N %0d", s[i]);
    $display("getc N %0d", s.getc(i));
    i = -1;
    $display("index -1 %0d", s[i]);
    $display("getc -1 %0d", s.getc(i));
    i = 0;
    $display("index empty %0d", e[i]);
    $display("getc empty %0d", e.getc(i));
  end
endmodule
