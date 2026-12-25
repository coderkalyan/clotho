// 13.5.2: adding and deleting other entries leaves a reference to an element valid.
module top;
  int a[int];
  function automatic void hold(ref int r);
    for (int i = 0; i < 1000; i++)
      if (i != 500) a[i] = i;
    r = 77;
    $display("after adding %0d", a[500]);
    for (int i = 0; i < 1000; i++)
      if (i != 500) a.delete(i);
    a[500] = 78;
    $display("after deleting %0d", r);
  endfunction
  initial begin
    a[500] = 1;
    hold(a[500]);
    $display("num %0d", a.num());
  end
endmodule
