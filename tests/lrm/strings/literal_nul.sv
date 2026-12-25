// "\0" characters are removed when a literal is assigned to a string.
module t;
  string s;
  initial begin
    s = "hello\0world";
    $display("[%s] %0d", s, s.len());
    s = "\0ab\0";
    $display("[%s] %0d", s, s.len());
    s = "\0";
    $display("[%s] %0d", s, s.len());
  end
endmodule
