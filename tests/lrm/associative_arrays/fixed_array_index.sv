// 7.8.5: a fixed-size unpacked array is a legal index type.
module top;
  typedef int pair_t[2];
  int a[pair_t];
  pair_t p;
  initial begin
    p = '{1, 2};
    a[p] = 10;
    p = '{2, 1};
    a[p] = 20;
    p = '{1, 2};
    $display("num %0d value %0d", a.num(), a[p]);
  end
endmodule
