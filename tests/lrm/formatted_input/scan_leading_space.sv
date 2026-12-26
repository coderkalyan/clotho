// 21.3.4.3: white space (blanks, tabs, newlines, formfeeds) leading an input
// field is ignored for every conversion except c.
module scan_leading_space;
  real a;
  integer code;
  initial begin
    code = $sscanf(" \t\n\f1.5", "%f", a);
    $display("%0d %f", code, a);
  end
endmodule
