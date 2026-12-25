// `resetall does not affect text macros (22.3, 22.5).
`define A 5
`resetall
module t;
  initial begin
`ifdef A
    $display("%0d", `A);
`else
    $display("A not defined");
`endif
  end
endmodule
