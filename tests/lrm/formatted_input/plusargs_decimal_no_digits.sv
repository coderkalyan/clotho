// 21.6 with Table 21-7: a sign or an underscore without a digit is not a decimal
// number, so %d writes the variable with 'bx. Zero is only for an empty remainder.
module plusargs_decimal_no_digits;
  logic [7:0] v;
  integer code;
  initial begin
    v = 7;
    code = $value$plusargs("MINUS=%d", v);
    $display("minus: %b %b", code != 0, v);
    v = 7;
    code = $value$plusargs("PLUS=%d", v);
    $display("plus: %b %b", code != 0, v);
    v = 7;
    code = $value$plusargs("UNDER=%d", v);
    $display("underscore: %b %b", code != 0, v);
    v = 7;
    code = $value$plusargs("EMPTY=%d", v);
    $display("empty: %b %b", code != 0, v);
  end
endmodule
