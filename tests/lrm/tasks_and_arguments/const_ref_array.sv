module top;
  int a[2];
  task automatic total(const ref int r[2]);
    int n;
    n = r[0];
    $display("total %0d", n + r[1]);
  endtask
  initial begin
    a[0] = 1;
    a[1] = 2;
    total(a);
  end
endmodule
