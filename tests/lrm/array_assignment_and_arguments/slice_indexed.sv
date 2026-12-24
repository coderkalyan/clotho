module top;
  int a [7:0];
  int b [0:7];
  int i;
  int j;
  initial begin
    a = '{default: 1};
    b = '{0, 10, 20, 30, 40, 50, 60, 70};
    i = 2;
    j = 5;
    a[i +: 2] = b[j -: 2];
    $display("a[4]=%0d a[3]=%0d a[2]=%0d a[1]=%0d", a[4], a[3], a[2], a[1]);
    $finish;
  end
endmodule
