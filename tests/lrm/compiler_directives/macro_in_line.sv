// Macros are expanded within a compiler directive (22.2): here the number of
// `line.
`define NUMBER 70
module t;
  initial
`line `NUMBER "orig.v" 0
    $display("%0d", `__LINE__);
endmodule
