// realtoa() replaces the string with a text from which atoreal() recovers the
// exact value. The text itself is not defined.
module t;
  string s;
  real r;
  initial begin
    s = "9 previous text";
    r = 1.5;
    s.realtoa(r);
    $display("short %b", s.atoreal() == r);
    r = 0.1 + 0.2;
    s.realtoa(r);
    $display("17 digits %b", s.atoreal() == r);
    r = 123456789.123;
    s.realtoa(r);
    $display("12 digits %b", s.atoreal() == r);
    r = 1.0e-10;
    s.realtoa(r);
    $display("tiny %b", s.atoreal() == r);
    r = 1.0e300;
    s.realtoa(r);
    $display("huge %b", s.atoreal() == r);
  end
endmodule
