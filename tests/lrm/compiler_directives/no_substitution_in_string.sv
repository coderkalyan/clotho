// Neither macros nor formal arguments are substituted in a string literal
// (22.5.1).
`define HI Hello
`define LO "`HI, world"
`define H(x) "Hello, x"
module t;
  initial begin
    $display("`HI, world");
    $display(`LO);
    $display(`H(world));
  end
endmodule
