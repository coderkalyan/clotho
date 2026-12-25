// 7.12: a range select after the with clause applies to the result: 24+41 is 'h41.
module top;
  int a[] = '{24, 41};
  int y;
  initial begin
    y = a.sum() with (item)[7:4];
    $display("y=%0d", y);
  end
endmodule
