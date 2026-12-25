// In an ignored block a quote in a comment starts no string, and /* or // in a
// string starts no comment (22.6, 5.4, 5.9), so the `else is seen.
module t;
  initial begin
`ifdef NONE
    // don't " stop
    $display("/*"); $display("//"); `else
    $display("yes");
`endif
  end
endmodule
