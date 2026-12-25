module top;
  int d [3:0] = '{13, 12, 11, 10};
  int one [1];
  int i;
  initial begin
    one = d[2:2];
    $display("constant read %0d", one[0]);
    d[0:0] = one;
    $display("constant write %0d %0d", d[0], d[1]);
    i = 1;
    one = d[i +: 1];
    $display("+: read %0d", one[0]);
    one[0] = 99;
    d[i +: 1] = one;
    $display("+: write %0d %0d %0d", d[2], d[1], d[0]);
    i = 3;
    one = d[i -: 1];
    $display("-: read %0d", one[0]);
  end
endmodule
