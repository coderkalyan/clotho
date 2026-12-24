// A write by index or by method triggers an event control on the string when,
// and only when, it changes the value.
module t;
  string s = "abc";
  int n = 0;
  always @(s) n = n + 1;
  initial begin
    #1 s[0] = "a";
    #1 $display("same character %0d", n);
    s[0] = 0;
    #1 $display("zero %0d", n);
    s[0] = "X";
    #1 $display("index %0d", n);
    s.putc(1, "Y");
    #1 $display("putc %0d", n);
    s.itoa(7);
    #1 $display("itoa %0d", n);
    $finish;
  end
endmodule
