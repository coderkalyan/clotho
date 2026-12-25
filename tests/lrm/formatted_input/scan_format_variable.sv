// 21.3.4.3: the format can be an expression of string data type, so the
// conversion for a real destination is known only when the call executes.
module scan_format_variable;
  string format;
  real a;
  integer code;
  initial begin
    for (int i = 0; i < 2; i++) begin
      if (i == 0) format = "%f";
      else format = "%*f %e";
      code = $sscanf("1.5 2.5", format, a);
      $display("%0d %f", code, a);
    end
  end
endmodule
