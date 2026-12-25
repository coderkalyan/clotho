// %s prints an unpacked array of byte from its left bound to its right bound,
// whichever bound is the lower index.
module top;
  byte up [0:2] = '{"x", "y", "z"};
  byte down [2:0] = '{"x", "y", "z"};
  byte dyn [] = '{"x", "y", "z"};
  byte que [$] = '{"x", "y", "z"};
  initial begin
    $display("%s", up);
    $display("%s", down);
    $display("%s", dyn);
    $display("%s", que);
  end
endmodule
