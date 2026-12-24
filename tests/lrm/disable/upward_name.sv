// A simple block name not found in the module is looked for in the modules above it
// (23.8, 23.9).
module child;
  initial
    #5 disable blk;
endmodule

module top;
  child c();

  initial begin : blk
    #10 $display("blk finished");
  end

  initial
    #20 $display("done");
endmodule
