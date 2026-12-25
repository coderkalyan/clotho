// An = before a comma or the right parenthesis gives an empty default
// (22.5.1), so the argument may be left out.
`define LAST(x, y=) $display("<", x, y, ">")
`define FIRST(x=, y="b") $display("<", x, y, ">")
module t;
  initial begin
    `LAST("a");
    `FIRST();
  end
endmodule
