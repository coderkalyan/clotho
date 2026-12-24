// Table 21-7: %d matches a single x, X, z, Z or ?, which sets every bit
// (5.7.1); a digit after it belongs to the next field.
module top;
  integer code, n;
  logic [7:0] v;
  initial begin
    code = $sscanf("x", "%d", v); $display("%0d %b", code, v);
    code = $sscanf("Z", "%d", v); $display("%0d %b", code, v);
    code = $sscanf("?", "%d", v); $display("%0d %b", code, v);
    code = $sscanf("X5", "%d%d", v, n); $display("%0d %b %0d", code, v, n);
  end
endmodule
