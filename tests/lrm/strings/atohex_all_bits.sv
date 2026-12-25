// The conversions return the low 32 bits of the value: no saturation at the
// largest int, and none above 32 bits.
module t;
  string s;
  initial begin
    s = "DEADBEEF";
    $display("hex %h", s.atohex());
    s = "37777777777";
    $display("oct %h", s.atooct());
    s = "10000000000000000000000000000001";
    $display("bin %h", s.atobin());
    s = "4294967297";
    $display("decimal over 32 bits %0d", s.atoi());
    s = "123456789";
    $display("hex over 32 bits %h", s.atohex());
  end
endmodule
