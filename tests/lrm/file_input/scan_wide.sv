// 21.3.4.3: arguments of any length can be used.
module top;
  integer code;
  logic [99:0] v;
  initial begin
    code = $sscanf("fedcba9876543210f1e2d3c4b", "%h", v);
    $display("%0d %h", code, v);
    code = $sscanf("1234567890123456789012345678", "%d", v);
    $display("%0d %0d", code, v);
    code = $sscanf("-1", "%d", v);
    $display("%0d %h", code, v);
  end
endmodule
