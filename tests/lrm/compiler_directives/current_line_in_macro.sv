// `__LINE__ in macro text is processed where the macro is used (22.2, 22.13), so
// it gives the line of the usage, also through a second macro.
`define HERE `__LINE__
`define SHOW $display("nested %0d", `HERE)
module t;
  initial begin
    $display("first %0d", `HERE);
    $display("second %0d", `HERE);
    `SHOW;
  end
endmodule
