// A macro may be redefined, also with arguments. The latest definition read
// before a usage prevails (22.5.1).
module t;
  initial begin
`define A 1
    $display("%0d", `A);
`define A 2
    $display("%0d", `A);
`define A(x) (x + 1)
    $display("%0d", `A(5));
  end
endmodule
