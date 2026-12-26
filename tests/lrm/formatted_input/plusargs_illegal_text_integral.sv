// 21.6: if the remainder is not entirely one number of the real conversion, an
// integral variable is written with 'bx.
module plusargs_illegal_text_integral;
  logic [7:0] v;
  integer code;
  initial begin
    v = 7;
    code = $value$plusargs("TAIL=%f", v);
    $display("letters after number: %b %b", code != 0, v);
    v = 7;
    code = $value$plusargs("EXP=%f", v);
    $display("unfinished exponent: %b %b", code != 0, v);
    v = 7;
    code = $value$plusargs("SIGN=%f", v);
    $display("sign only: %b %b", code != 0, v);
  end
endmodule
