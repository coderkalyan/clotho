// 7.12.3: a with expression wider than the element widens the sum.
module top;
  logic bits[8] = '{1'b1, 1'b1, 1'b1, 1'b0, 1'b1, 1'b0, 1'b1, 1'b0};
  int y;
  initial begin
    y = bits.sum() with (int'(item));
    $display("y=%0d", y);
  end
endmodule
