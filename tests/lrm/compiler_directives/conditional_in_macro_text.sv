// Conditional directives in macro text are hidden from the block that holds the
// definition (22.6) and processed where the macro is used (22.2, 22.5.1).
`define ON
module t;
  initial begin
`ifdef ON
`define PICK `ifdef FAST 1 `else 2 `endif
    $display("%0d", `PICK);
`define FAST
    $display("%0d", `PICK);
`else
    $display("wrong");
`endif
  end
endmodule
