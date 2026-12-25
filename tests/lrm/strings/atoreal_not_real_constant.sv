// atoreal() stops where the text leaves the syntax of real constants, which
// has no hexadecimal or infinite numbers, and returns 0 without digits.
module t;
  string s;
  initial begin
    s = "0x10";
    $display("hexadecimal %f", s.atoreal());
    s = "inf";
    $display("infinity %f", s.atoreal());
    s = "";
    $display("empty %f", s.atoreal());
  end
endmodule
