// 7.12.3: the result has the element type: it wraps to 8 bits, then sign-extends.
module top;
  byte b[$] = '{100, 100};
  int y;
  initial begin
    y = b.sum();
    $display("y=%0d", y);
  end
endmodule
