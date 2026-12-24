// 7.8.7, 13.5: the copy-out of an output or inout argument assigns to the actual,
// so it allocates a nonexistent element.
module top;
  int a[int];
  int d[int] = '{default: 10};
  function automatic void put(output int o);
    o = 4;
  endfunction
  function automatic void bump(inout int io);
    io = io + 1;
  endfunction
  initial begin
    put(a[1]);
    $display("output %0d num %0d", a[1], a.num());
    bump(d[2]);
    $display("inout %0d num %0d", d[2], d.num());
  end
endmodule
