// 7.4.6, 11.4.5: arrays with the same entries are equal, in whatever order they were
// written. A different value, index or number of entries makes them unequal.
module top;
  int a[int], b[int], c[int], d[int];
  initial begin
    $display("empty == %0d", a == b);
    a[1] = 10;
    a[2] = 0;
    b[2] = 0;
    b[1] = 10;
    $display("same == %0d != %0d", a == b, a != b);
    b[2] = 21;
    $display("value == %0d != %0d", a == b, a != b);
    c[1] = 10;
    c[3] = 0;
    $display("index == %0d != %0d", a == c, a != c);
    d[1] = 10;
    $display("larger left == %0d", a == d);
    $display("larger right == %0d", d == a);
  end
endmodule
