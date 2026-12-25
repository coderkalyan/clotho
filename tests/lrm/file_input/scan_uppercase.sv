// 21.3.4.3: %B, %O, %D, %H, %C and %S are the same as their lowercase forms.
module top;
  integer code, b, o, d, h;
  logic [7:0] c;
  string s;
  initial begin
    code = $sscanf("10 17 -9 fe q str", "%B %O %D %H %C %S", b, o, d, h, c, s);
    $display("%0d %0b %0o %0d %0h %c %s", code, b, o, d, h, c, s);
  end
endmodule
