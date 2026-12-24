// Between two `" an actual argument is substituted, with the white space inside it
// but not that at its ends (22.5.1).
`define SHOW(e) $display(`"<e> = %0d`", e)
module t;
  int a = 1;
  int b = 2;
  initial begin
    `SHOW(a + b);
    `SHOW( b );
  end
endmodule
