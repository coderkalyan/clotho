// A macro can be used anywhere after its definition in the compilation unit,
// whatever block or module holds the definition (22.5.1).
module other;
  initial begin : block
    int unused;
`define INSIDE 5
    unused = `INSIDE;
  end
endmodule
module t;
  initial $display("%0d", `INSIDE);
endmodule
