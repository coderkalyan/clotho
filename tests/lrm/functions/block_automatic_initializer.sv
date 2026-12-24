// 6.21: the initializer of an automatic variable runs on each entry to the block.
module top;
  initial
    for (int i = 0; i < 2; i++) begin
      automatic int n = i * 10;
      for (int j = 0; j < 2; j++) begin
        n++;
        $display("%0d", n);
      end
    end
endmodule
