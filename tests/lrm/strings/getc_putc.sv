// getc reads and putc replaces the character at an index counted from 0.
module t;
  string s;
  initial begin
    s = "abc";
    $display("%0d %0d", s.getc(0), s.getc(2));
    s.putc(0, "X");
    s.putc(2, "Z");
    $display("[%s] %0d", s, s.len());
  end
endmodule
