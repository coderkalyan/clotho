// $dumpvars takes modules and variables, not named blocks.
module t;
  initial begin : blk
    logic n;
    n = 1;
  end
  initial begin
    $dumpfile("vcd_files_block_argument.vcd");
    $dumpvars(0, t.blk);
    #5 $dumpflush;
  end
endmodule
