// 7.12.5, 11.3.4: comparing two int values gives a bit, so an array of bit takes the result.
module top;
  int a[] = '{2, 3, 4};
  int b[] = '{2, 3, 5};
  bit r[];
  initial begin
    r = a.map(x) with (x == b[x.index]);
    $display("%b %b %b", r[0], r[1], r[2]);
  end
endmodule
