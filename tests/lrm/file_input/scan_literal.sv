// 21.3.4.3 b): an ordinary character matches exactly the next input character;
// it does not skip white space, and a mismatch ends the scan.
module top;
  integer code, a, b;
  initial begin
    a = 99; b = 99;
    code = $sscanf("1,2", "%d,%d", a, b);  $display("match %0d %0d %0d", code, a, b);
    a = 99; b = 99;
    code = $sscanf("1;2", "%d,%d", a, b);  $display("differs %0d %0d %0d", code, a, b);
    a = 99; b = 99;
    code = $sscanf("1 ,2", "%d,%d", a, b); $display("space %0d %0d %0d", code, a, b);
  end
endmodule
