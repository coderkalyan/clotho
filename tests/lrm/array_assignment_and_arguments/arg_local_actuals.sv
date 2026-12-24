// 7.7, 7.6, 13.5: automatic variables of a task are actuals for formals of another kind, in
// both directions.
module top;
  task automatic show(input int o []);
    $display("input %0d: %0d %0d %0d", o.size(), o[0], o[1], o[2]);
  endtask
  task automatic fill(output int o [3]);
    o = '{7, 8, 9};
  endtask
  task automatic run();
    int f [3];
    int d [];
    f = '{1, 2, 3};
    show(f);
    fill(d);
    $display("output %0d: %0d %0d %0d", d.size(), d[0], d[1], d[2]);
  endtask
  initial begin
    run();
    $finish;
  end
endmodule
