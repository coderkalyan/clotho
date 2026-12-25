// 21.3.4.3: the format may be a string or an integral variable, and one call
// uses the value the variable has each time.
module top;
  integer code, n, i;
  string src, fmt;
  logic [15:0] pf;
  initial begin
    src = "12";
    fmt = "%d";
    for (i = 0; i < 2; i = i + 1) begin
      code = $sscanf(src, fmt, n);
      $display("string %0d %0d", code, n);
      fmt = "%h";
    end
    pf = "%o";
    code = $sscanf(src, pf, n);
    $display("integral %0d %0d", code, n);
  end
endmodule
