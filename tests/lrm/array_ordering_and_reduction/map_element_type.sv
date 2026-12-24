// 7.12.5: the result's elements have the with expression's type, here int for a byte array.
module top;
  byte b[] = '{100, -3};
  int k = 1000;
  int r[];
  initial begin
    r = b.map() with (int'(item) * k);
    $display("%0d %0d", r[0], r[1]);
  end
endmodule
