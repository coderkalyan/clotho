// $display is one name, so the formal argument "display" is not in it (22.5.1).
`define SHOW(display) $display("%0d", display)
module t;
  initial `SHOW(7);
endmodule
