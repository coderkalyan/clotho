// 7.8.7, 7.9.4, 13.5.2: a nonexistent element of the traversed array itself is allocated
// when it is passed by reference, which is before the method looks for the first index.
module top;
  int a[int];
  int status;
  initial begin
    a[9] = 1;
    status = a.first(a[4]);
    $display("first %0d num %0d value %0d", status, a.num(), a[4]);
  end
endmodule
