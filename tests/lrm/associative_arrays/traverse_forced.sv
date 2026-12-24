// 10.6.2, 7.9.4: a force overrides the index that first() assigns to its argument. After
// the release the next call assigns it.
module top;
  int a[int];
  int k, status;
  initial begin
    a[10] = 0;
    force k = 55;
    #1 status = a.first(k);
    #1 $display("forced %0d index %0d", status, k);
    release k;
    #1 status = a.first(k);
    #1 $display("released %0d index %0d", status, k);
  end
endmodule
