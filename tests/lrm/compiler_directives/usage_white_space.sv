// White space may separate the macro name from the left parenthesis of a usage
// (22.5.1). A newline is white space too (5.3).
`define ADD(x, y) (x + y)
module t;
  initial begin
    $display("%0d", `ADD (1, 2));
    $display("%0d", `ADD
      (3,
       4));
  end
endmodule
