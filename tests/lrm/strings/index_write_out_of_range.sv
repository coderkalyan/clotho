// Writing a character outside 0 to N-1 changes nothing, by index and by putc.
module t;
  string s, e;
  int i;
  initial begin
    s = "abc";
    i = 3;
    s[i] = "d";
    $display("index N [%s] %0d", s, s.len());
    s.putc(i, "d");
    $display("putc N [%s] %0d", s, s.len());
    i = -1;
    s[i] = "d";
    $display("index -1 [%s] %0d", s, s.len());
    s.putc(i, "d");
    $display("putc -1 [%s] %0d", s, s.len());
    i = 0;
    e[i] = "d";
    $display("index empty [%s] %0d", e, e.len());
    e.putc(i, "d");
    $display("putc empty [%s] %0d", e, e.len());
  end
endmodule
