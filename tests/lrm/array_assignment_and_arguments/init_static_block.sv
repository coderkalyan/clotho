// 10.5, 7.6: the initializer of a static variable copies and converts another array
// variable. The variables are declared in one block, where the initializers run in
// declaration order (ruling 21 of processes_and_events.md).
module top;
  initial begin
    static int f [2] = '{1, 2};
    static int d [] = '{3, 4};
    static int q [$] = '{5, 6};
    static int dd [] = d;
    static int df [] = f;
    static int dq [] = q;
    static int qf [$] = f;
    static int qd [$] = d;
    f[0] = 9;
    d[0] = 9;
    q[0] = 9;
    $display("dynamic from dynamic %0d: %0d %0d", dd.size(), dd[0], dd[1]);
    $display("dynamic from fixed %0d: %0d %0d", df.size(), df[0], df[1]);
    $display("dynamic from queue %0d: %0d %0d", dq.size(), dq[0], dq[1]);
    $display("queue from fixed %0d: %0d %0d", qf.size(), qf[0], qf[1]);
    $display("queue from dynamic %0d: %0d %0d", qd.size(), qd[0], qd[1]);
    $finish;
  end
endmodule
