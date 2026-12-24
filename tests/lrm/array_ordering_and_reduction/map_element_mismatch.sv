// 7.6, 7.12.5: the result is an array of byte, which cannot be assigned to an array of int.
module top;
  byte b[] = '{100, -3};
  int k = 1000;
  int r[];
  initial begin
    r = b.map() with (item);
    $display("%0d %0d", r[0], r[1]);
  end
endmodule
