// An `else in a comment or a string literal is hidden and does not end an ignored
// block (22.6).
module t;
  initial begin
`ifdef NONE
    // `else
    $display("wrong 1");
    /* a comment
`else
    */
    $display("wrong 2");
    $display("`else");
    $display("wrong 3");
`endif
    $display("done");
  end
endmodule
