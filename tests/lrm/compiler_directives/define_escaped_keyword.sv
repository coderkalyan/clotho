// An escaped keyword is an identifier (5.6.1), so it can name a macro (22.5.1).
`define \wire 5
module t;
  wire [2:0] w;
  assign w = `\wire ;
  initial #1 $display("%0d", w);
endmodule
