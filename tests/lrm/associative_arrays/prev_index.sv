// 7.9.7: prev() finds the largest smaller index, whether or not its argument is
// an entry; with none it returns 0 and leaves the argument unchanged.
module top;
  int a[int];
  function automatic void step(int start);
    int ix, status;
    ix = start;
    status = a.prev(ix);
    $display("prev(%0d) %0d index %0d", start, status, ix);
  endfunction
  initial begin
    step(5);
    a[10] = 1;
    a[20] = 2;
    a[30] = 3;
    step(40);
    step(30);
    step(15);
    step(10);
    step(5);
  end
endmodule
