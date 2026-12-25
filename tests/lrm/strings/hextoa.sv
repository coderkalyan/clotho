// hextoa(), octtoa() and bintoa() replace the string with the digits that %0h,
// %0o and %0b print: no sign and no leading zeros.
module t;
  string s;
  initial begin
    s = "a previous text that is longer than any result";
    s.hextoa(-5);
    $display("hex negative [%s] %0d", s, s.len());
    s.hextoa(255);
    $display("hex [%s] %0d", s, s.len());
    s.hextoa(0);
    $display("hex zero [%s] %0d", s, s.len());
    s.octtoa(-1);
    $display("oct negative [%s] %0d", s, s.len());
    s.octtoa(8);
    $display("oct [%s] %0d", s, s.len());
    s.bintoa(-1);
    $display("bin negative [%s] %0d", s, s.len());
    s.bintoa(5);
    $display("bin [%s] %0d", s, s.len());
  end
endmodule
