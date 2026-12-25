// x, z and ? are digits of the hexadecimal, octal and binary bases, but not of
// the decimal one, where they stop the scan.
module t;
  string s;
  integer r;
  initial begin
    s = "0x1F";
    $display("hex x %h", s.atohex());
    s = "1?";
    $display("hex ? %h", s.atohex());
    s = "7z";
    $display("oct z %o", s.atooct());
    s = "1x0z";
    r = s.atobin();
    $display("bin x z %b", r[3:0]);
    s = "1x";
    $display("decimal x %0d", s.atoi());
  end
endmodule
