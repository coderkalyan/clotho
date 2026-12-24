// 10.4.2: every execution of one statement schedules an update of its own, with its
// own target and value.
module top;
  int a [0:3];

  initial begin
    a = '{-1, -1, -1, -1};
    for (int i = 0; i < 4; i++)
      a[i] <= i * 10;
    $display("before %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
    #1 $display("after %0d %0d %0d %0d", a[0], a[1], a[2], a[3]);
  end
endmodule
