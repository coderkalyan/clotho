module top;
  int a [1:3];
  int t [5:1];
  initial begin
    a = {1, 2, 3};
    $display("a: %0d %0d %0d", a[1], a[2], a[3]);
    t = {a, 4, 5};
    $display("t[5]=%0d t[4]=%0d t[3]=%0d t[2]=%0d t[1]=%0d", t[5], t[4], t[3], t[2], t[1]);
    $finish;
  end
endmodule
