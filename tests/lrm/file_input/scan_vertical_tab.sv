// 21.3.4.3 a): white space is blanks, tabs, newlines and formfeeds. A vertical
// tab is not, so %d does not skip it.
module top;
  integer code, n;
  initial begin
    code = $sscanf("\v5", "%d", n);
    $display("%0d", code);
  end
endmodule
