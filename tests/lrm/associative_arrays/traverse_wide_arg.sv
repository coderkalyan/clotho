// 7.9.8, 7.8.4: a traversal argument need only be assignment compatible with the index
// type. next() converts it to the index type before comparing.
module top;
  int a[byte], b[int];
  int ix, status;
  int unsigned u;
  initial begin
    a[-3] = 1;
    a[4] = 2;
    status = a.first(ix);
    $display("wider first %0d index %0d", status, ix);
    status = a.next(ix);
    $display("wider next %0d index %0d", status, ix);
    b[-1] = 1;
    b[5] = 2;
    status = b.first(u);
    $display("unsigned first %0d index %0d", status, u);
    status = b.next(u);
    $display("unsigned next %0d index %0d", status, u);
  end
endmodule
