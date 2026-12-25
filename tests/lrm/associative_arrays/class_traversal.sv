// 7.8.3, 7.9.4, 7.9.6: first() and next() visit every class index once, null
// included. The order is arbitrary, so only order-independent totals are shown.
module top;
  class C;
    int v;
  endclass
  int a[C];
  C c1, c2, h;
  int visits, sum;
  initial begin
    c1 = new;
    c2 = new;
    a[c1] = 1;
    a[null] = 2;
    a[c2] = 4;
    if (a.first(h))
      do begin
        visits++;
        sum += a[h];
      end while (a.next(h));
    $display("visits %0d sum %0d", visits, sum);
  end
endmodule
