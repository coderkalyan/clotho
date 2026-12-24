// A left parenthesis after white space is macro text, not a list of formals.
// One after the usage of a macro without arguments is left alone (22.5.1).
`define SUM (3 + 4)
`define CALL twice
module t;
  function int twice(int x);
    return 2 * x;
  endfunction
  initial begin
    $display("%0d", `SUM * 2);
    $display("%0d", `CALL(4));
  end
endmodule
