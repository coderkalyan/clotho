// A macro with blank text is defined and is replaced by nothing. As an actual
// argument it takes the place of the default (22.5.1).
`define EMPTY
`define SHOW(x="default") $display("<", x, ">")
module t;
  initial begin
`ifdef EMPTY
    $display("defined");
`endif
    $display("%0d", 1 `EMPTY + 1);
    `SHOW();
    `SHOW(`EMPTY);
  end
endmodule
