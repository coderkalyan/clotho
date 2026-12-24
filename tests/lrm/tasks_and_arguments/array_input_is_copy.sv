module top;
  int d[];
  int f[2];
  task change(input int a[], input int b[2]);
    a[0] = 9;
    b[0] = 8;
    $display("inside dynamic %0d fixed %0d", a[0], b[0]);
  endtask
  initial begin
    d = new[2];
    d[0] = 1;
    f[0] = 2;
    change(d, f);
    $display("outside dynamic %0d fixed %0d", d[0], f[0]);
  end
endmodule
