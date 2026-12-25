// A continuous assignment follows the array and the variables of the with expression (7.12, 10.3.2).
module top;
  int a[3] = '{1, 5, 9};
  int lim = 4;
  int n;
  assign n = a.find(x) with (x > lim).size();
  initial begin
    #1 $display("start %0d", n);
    lim = 0;
    #1 $display("limit changed %0d", n);
    a[0] = -1;
    #1 $display("element changed %0d", n);
  end
endmodule
