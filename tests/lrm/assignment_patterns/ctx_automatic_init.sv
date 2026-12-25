// 10.9, 6.21: a pattern that initializes an automatic variable is evaluated at each entry to the block.
module top;
  initial begin
    for (int i = 0; i < 2; i++) begin
      automatic int k [2] = '{i, i + 10};
      $display("%0d %0d", k[0], k[1]);
    end
  end
endmodule
