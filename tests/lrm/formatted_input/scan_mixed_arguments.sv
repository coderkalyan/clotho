// 21.3.4.3: each result is placed in the variable given by the corresponding
// argument, also when real and other destinations alternate.
module scan_mixed_arguments;
  int i;
  real r;
  string s;
  shortreal sr;
  byte unsigned h;
  integer code;
  initial begin
    code = $sscanf("7 2.5 abc 0.5 1f", "%d %f %s %g %h", i, r, s, sr, h);
    $display("%0d %0d %f %s %f %0d", code, i, r, s, sr, h);
  end
endmodule
