// 21.3.4.3, Table 21-7: %% expects a single % and assigns nothing.
module top;
  integer code, a, b;
  initial begin
    a = 99; b = 99;
    code = $sscanf("50%7", "%d%%%d", a, b); $display("match %0d %0d %0d", code, a, b);
    a = 99; b = 99;
    code = $sscanf("50#7", "%d%%%d", a, b); $display("differs %0d %0d %0d", code, a, b);
  end
endmodule
