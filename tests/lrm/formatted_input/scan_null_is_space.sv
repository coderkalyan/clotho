// 21.3.4.3: for $sscanf, null characters are white space, so they are skipped
// before a number and end the number they follow.
module scan_null_is_space;
  logic [10*8:1] str;
  real a, b;
  integer code;
  initial begin
    str = {"1.5", 8'h00, "2.5"};
    code = $sscanf(str, "%f%f", a, b);
    $display("%0d %f %f", code, a, b);
  end
endmodule
