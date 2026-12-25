// A continuous assignment that calls a method of a string follows every kind
// of change to the string.
module t;
  string s, u;
  int n;
  assign u = s.toupper();
  assign n = s.len();
  initial begin
    s = "abc";
    #1 $display("assign [%s] %0d", u, n);
    s[0] = "x";
    #1 $display("index [%s] %0d", u, n);
    s.putc(1, "y");
    #1 $display("putc [%s] %0d", u, n);
    s.itoa(42);
    #1 $display("itoa [%s] %0d", u, n);
  end
endmodule
