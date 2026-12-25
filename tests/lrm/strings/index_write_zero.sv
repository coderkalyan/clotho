// Assigning the value 0 to a character is ignored.
module t;
  string s;
  initial begin
    s = "Hi";
    s[1] = "\0";
    $display("[%s] %0d", s, s.len());
    s[0] = 0;
    $display("[%s] %0d", s, s.len());
    s.putc(0, 0);
    $display("[%s] %0d", s, s.len());
  end
endmodule
