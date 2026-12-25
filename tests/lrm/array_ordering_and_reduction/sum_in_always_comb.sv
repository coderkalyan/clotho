// 7.12.3, 9.2.2.2.1, 10.3.2: always_comb and a continuous assignment follow the array and a
// variable read in the with expression.
module top;
  int a[3] = '{1, 2, 3};
  int k = 1;
  int total;
  int w;
  always_comb total = a.sum(x) with (x * k);
  assign w = a.sum(x) with (x * k);
  initial begin
    #1 $display("start: always_comb %0d assign %0d", total, w);
    k = 10;
    #1 $display("variable changed: always_comb %0d assign %0d", total, w);
    a[1] = 5;
    #1 $display("element changed: always_comb %0d assign %0d", total, w);
  end
endmodule
