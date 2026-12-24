module top;
  int a[3];
  int i;
  task automatic assign_nine(ref int r);
    i = 2;
    r = 9;
  endtask
  initial begin
    i = 0;
    assign_nine(a[i]);
    $display("%0d %0d %0d", a[0], a[1], a[2]);
  end
endmodule
