// 7.9.6: next() finds the smallest greater index, whether or not its argument is
// an entry; with none it returns 0 and leaves the argument unchanged.
module top;
  int a[int];
  function automatic void step(int start);
    int ix, status;
    ix = start;
    status = a.next(ix);
    $display("next(%0d) %0d index %0d", start, status, ix);
  endfunction
  initial begin
    step(5);
    a[10] = 1;
    a[20] = 2;
    a[30] = 3;
    step(5);
    step(10);
    step(15);
    step(30);
    step(40);
  end
endmodule
