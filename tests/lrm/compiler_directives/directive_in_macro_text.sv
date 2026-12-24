// A directive in macro text is ignored until the macro is used, and is processed
// there (22.2, 22.5.1).
`define SET `define FLAG
`define CLEAR `undef FLAG
module t;
  initial begin
`ifdef FLAG
    $display("1 set");
`else
    $display("1 clear");
`endif
    `SET
`ifdef FLAG
    $display("2 set");
`else
    $display("2 clear");
`endif
    `CLEAR
`ifdef FLAG
    $display("3 set");
`else
    $display("3 clear");
`endif
  end
endmodule
