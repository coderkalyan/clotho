// `celldefine and `endcelldefine need not be paired and may appear anywhere, also
// inside a statement (22.10).
`endcelldefine
`celldefine
`celldefine
module leaf(output logic o);
  assign o = 1'b1;
`endcelldefine
endmodule
module t;
  wire w;
  leaf u(.o(w));
  initial
    #1 $display("%b",
`celldefine
      w);
endmodule
