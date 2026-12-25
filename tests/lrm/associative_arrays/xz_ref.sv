// 7.8.6, 13.5.2: an element with an x index passed by reference allocates nothing;
// the formal starts at the nonexistent entry value and is detached from the array.
module top;
  typedef logic [3:0] nib_t;
  int a[nib_t];
  nib_t k;
  function automatic void probe(ref int r);
    $display("start %0d", r);
    r = 5;
    $display("written %0d", r);
  endfunction
  initial begin
    a[0] = 10;
    k = 4'b000x;
    probe(a[k]);
    $display("num %0d value %0d", a.num(), a[0]);
  end
endmodule
