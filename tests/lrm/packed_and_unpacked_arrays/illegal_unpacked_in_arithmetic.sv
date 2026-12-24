module top;
  bit a [8] = '{0, 0, 0, 0, 0, 0, 0, 1};
  int y;
  initial begin
    y = a + 3;
    $display("%0d", y);
  end
endmodule
