// 7.9.8: a smaller argument that receives an index makes the method return -1, even
// when the index fits. With no index to deliver the result is 0 as usual.
module top;
  int a[int], none[int];
  byte ix;
  int status;
  initial begin
    a[5] = 1;
    a[7] = 2;
    status = a.first(ix);
    $display("first %0d index %0d", status, ix);
    status = a.next(ix);
    $display("next %0d index %0d", status, ix);
    status = a.next(ix);
    $display("next at the end %0d index %0d", status, ix);
    status = a.prev(ix);
    $display("prev %0d index %0d", status, ix);
    status = none.first(ix);
    $display("empty first %0d index %0d", status, ix);
  end
endmodule
