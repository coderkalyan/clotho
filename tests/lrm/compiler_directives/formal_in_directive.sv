// The scope of a formal argument is the whole macro text (22.5.1), also the
// directives in it.
`define DEF(NAME, V) `define NAME V
`define HAS(m) `ifdef m 1 `else 0 `endif
module t;
  initial begin
    `DEF(WIDTH, 3)
    $display("WIDTH %0d", `WIDTH);
    $display("has WIDTH %0d", `HAS(WIDTH));
    $display("has NONE %0d", `HAS(NONE));
  end
endmodule
