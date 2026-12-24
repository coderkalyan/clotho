// A comment may follow a directive on the same line (22.2, 5.2).
`define A 1
`default_nettype wire // net type
`celldefine /* cell */
`endcelldefine // no cell
module t;
  initial begin
`ifdef A // A is defined
    $display("A defined");
`undef A /* no more */
`else // no A
    $display("A not defined");
`endif // A
`ifdef A // A is not defined now
    $display("A still defined");
`endif /* A */
  end
endmodule
