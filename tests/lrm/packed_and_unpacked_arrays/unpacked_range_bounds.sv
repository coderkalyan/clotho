module top;
  int neg [-3:-1] = '{-30, -20, -10};
  int cross_zero [2:-2] = '{102, 101, 100, 99, 98};
  int one [5:5] = '{55};
  int high [100:103] = '{100, 101, 102, 103};
  int i;
  initial begin
    $write("neg");
    for (i = -3; i <= -1; i++) $write(" %0d", neg[i]);
    $write("\ncross_zero");
    for (i = -2; i <= 2; i++) $write(" %0d", cross_zero[i]);
    i = 5;
    $write("\none %0d", one[i]);
    $write("\nhigh");
    for (i = 100; i <= 103; i++) $write(" %0d", high[i]);
    neg[-3] = 1;
    i = -1;
    neg[i] = 3;
    $display("\nwritten %0d %0d %0d", neg[-3], neg[-2], neg[-1]);
  end
endmodule
