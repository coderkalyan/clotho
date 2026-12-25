module top;
  int b [2][];
  task automatic show(int a [][]);
    $display("rows %0d", a.size());
    $display("row 0 %0d: %0d", a[0].size(), a[0][0]);
    $display("row 1 %0d: %0d %0d", a[1].size(), a[1][0], a[1][1]);
  endtask
  initial begin
    b[0] = '{1};
    b[1] = '{2, 3};
    show(b);
    $finish;
  end
endmodule
