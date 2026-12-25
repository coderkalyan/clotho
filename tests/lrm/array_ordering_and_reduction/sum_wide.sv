// 7.12.3: the sum of elements wider than 64 bits carries through every bit.
module top;
  logic [99:0] a[] = '{100'h0_FFFF_FFFF_FFFF_FFFF, 100'h1};
  logic [99:0] y;
  initial begin
    y = a.sum();
    $display("%0h", y);
  end
endmodule
