// Table 21-7: x is an unknown digit to %h, so 0x1F has four digits and no prefix.
module top;
  integer code;
  logic [15:0] v;
  initial begin
    code = $sscanf("0x1F", "%h", v);
    $display("%0d %b", code, v);
  end
endmodule
