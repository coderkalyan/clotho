// `ifdef asks whether the macro is defined, whatever its text is (22.6).
`define ZERO 0
module t;
  initial begin
`ifdef ZERO
    $display("ZERO defined");
`else
    $display("ZERO not defined");
`endif
`ifdef (ZERO)
    $display("(ZERO) is 1");
`else
    $display("(ZERO) is 0");
`endif
  end
endmodule
