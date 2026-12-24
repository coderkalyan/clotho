module top;
  bit signed [31:0] a[0:2];
  task automatic add_ten(ref int r[3:1]);
    foreach (r[i]) r[i] = r[i] + 10;
  endtask
  initial begin
    a[0] = 1;
    a[1] = 2;
    a[2] = 3;
    add_ten(a);
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
