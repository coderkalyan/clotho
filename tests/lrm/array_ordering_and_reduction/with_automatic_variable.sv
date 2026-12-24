// 7.12, 9.3.2: the with expression reads the automatic variable of its own process.
module top;
  int a[3] = '{1, 2, 3};
  int r[3];
  initial begin
    for (int i = 0; i < 3; i++)
      fork
        automatic int k = i;
        #1 r[k] = a.sum(x) with (x * k);
      join_none
    #2 $display("%0d %0d %0d", r[0], r[1], r[2]);
  end
endmodule
