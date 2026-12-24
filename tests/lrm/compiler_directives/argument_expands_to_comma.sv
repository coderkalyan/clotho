// A macro usage in an actual argument is expanded only after substitution
// (22.5.1), so a comma in its text does not separate arguments.
`define PAIR 3, 4
`define CALL(args) add(args)
module t;
  function int add(int x, int y);
    return x + y;
  endfunction
  initial $display("%0d", `CALL(`PAIR));
endmodule
