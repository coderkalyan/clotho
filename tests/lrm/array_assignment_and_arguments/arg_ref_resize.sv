module top;
  int d [];
  function automatic void lengthen(ref int a []);
    a = {a, 4};
    $display("during: %0d", d.size());
    a[0] = 9;
  endfunction
  initial begin
    d = '{1, 2, 3};
    lengthen(d);
    $display("after: %0d %0d %0d %0d", d[0], d[1], d[2], d[3]);
    $finish;
  end
endmodule
