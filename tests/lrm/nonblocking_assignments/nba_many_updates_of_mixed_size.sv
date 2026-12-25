// 4.6 b), 10.4.2: a time step with a great many updates of different sizes performs all of
// them, in order.
module top;
  int m [5000];
  logic [299:0] w [4];
  int last, bad = 0;

  initial begin
    for (int i = 0; i < 5000; i++) begin
      m[i] <= i;
      w[i % 4] <= i;
      last <= i;
    end
    #1;
    foreach (m[i]) if (m[i] != i) bad++;
    foreach (w[i]) if (w[i] != 4996 + i) bad++;
    $display("bad %0d last %0d", bad, last);
  end
endmodule
