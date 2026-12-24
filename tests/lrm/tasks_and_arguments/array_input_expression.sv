module top;
  typedef int pair_t[2];
  function pair_t make();
    return '{5, 6};
  endfunction
  task show(input int a[2]);
    $display("%0d %0d", a[0], a[1]);
  endtask
  initial begin
    show('{3, 4});
    show(make());
  end
endmodule
