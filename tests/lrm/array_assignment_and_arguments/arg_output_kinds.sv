module top;
  int x [];
  int y [$];
  task automatic deliver(output int f [2:1], output int d []);
    f = '{1, 2};
    d = '{3, 4, 5};
  endtask
  task automatic collect(output int o [$]);
    o.push_back(10);
    o.push_back(20);
    o.push_back(30);
  endtask
  task automatic three(output int o [3]);
    o = '{7, 8, 9};
  endtask
  initial begin
    x = '{9, 9, 9, 9};
    y = '{9};
    deliver(x, y);
    $display("dynamic from fixed %0d: %0d %0d", x.size(), x[0], x[1]);
    $display("queue from dynamic %0d: %0d %0d %0d", y.size(), y[0], y[1], y[2]);
    y = '{9, 9};
    collect(y);
    $display("queue from queue %0d: %0d %0d %0d", y.size(), y[0], y[1], y[2]);
    y = '{9};
    three(y);
    $display("queue from fixed %0d: %0d %0d %0d", y.size(), y[0], y[1], y[2]);
    $finish;
  end
endmodule
