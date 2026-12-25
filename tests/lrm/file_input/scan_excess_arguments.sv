// 21.3.4.3: arguments left over when the format is exhausted are ignored.
module top;
  integer code, a, b;
  initial begin
    b = 99;
    code = $sscanf("5 6", "%d", a, b);
    $display("%0d %0d %0d", code, a, b);
  end
endmodule
