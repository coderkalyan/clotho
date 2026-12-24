// 9.2.2.2.1 a): a variable declared within the block is not in the list.
module top;
  int a, y;

  always_comb begin : blk
    static int k;
    y = a + k;
  end

  initial begin
    #1 blk.k = 5;
    #1 $display("k changed: y=%0d", y);
    a = 1;
    #1 $display("a changed: y=%0d", y);
  end
endmodule
