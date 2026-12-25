module top;
  int b [0:2];
  function automatic void poke(ref int a [3:1]);
    int total;
    total = 0;
    foreach (a[i])
      total += a[i];
    $display("sum: %0d", total);
    foreach (a[i])
      a[i] = 7;
    $display("during: %0d %0d %0d", b[0], b[1], b[2]);
  endfunction
  initial begin
    b = '{1, 2, 3};
    poke(b);
    $finish;
  end
endmodule
