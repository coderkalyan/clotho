// 7.9.4, 7.9.5: first() and last() give the smallest and largest index. For an empty
// array they return 0 and assign nothing.
module top;
  int a[int];
  int ix, status;
  initial begin
    ix = 42;
    status = a.first(ix);
    $display("empty first %0d index %0d", status, ix);
    status = a.last(ix);
    $display("empty last %0d index %0d", status, ix);
    a[20] = 1;
    a[30] = 2;
    a[10] = 3;
    status = a.first(ix);
    $display("first %0d index %0d", status, ix);
    status = a.last(ix);
    $display("last %0d index %0d", status, ix);
  end
endmodule
