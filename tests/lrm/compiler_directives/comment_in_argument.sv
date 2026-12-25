// The commas and parentheses in a comment do not separate or end actual arguments
// (22.5.1, 5.2, 5.4).
`define INTS(x, y) $display("%0d %0d", x, y)
module t;
  initial begin
    `INTS(1 /* , ) */, 2);
    `INTS(3, // , )
          4);
  end
endmodule
