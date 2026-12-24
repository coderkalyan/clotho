// The index of a character is converted to int, as the argument of getc and
// putc is: x bits become 0 and bits above the low 32 are dropped.
module t;
  string s;
  integer i;
  longint w;
  initial begin
    s = "abc";
    i = 'x;
    w = 64'h1_0000_0000;
    $display("getc x %0d", s.getc(i));
    $display("index x %0d", s[i]);
    $display("index wide %0d", s[w]);
    $display("substr x [%s]", s.substr(i, 1));
    s.putc(i, "X");
    $display("putc x [%s]", s);
    s[i] = "Y";
    $display("write x [%s]", s);
    s[w] = "Z";
    $display("write wide [%s]", s);
  end
endmodule
