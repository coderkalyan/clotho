// A variable input port is driven by an implied continuous assignment (6.5, 23.3.3), which a
// force overrides until release (10.6.2). The force can name the port or a ref port connected
// to it, which is the same variable (23.3.3.2), and never reaches what the port is connected
// to.
module forcer(ref int p);
  initial begin
    #1 force p = 99;
    #2 release p;
  end
endmodule

module child(input int i, input real r);
  forcer f(i);
  initial begin
    #1 force r = 2.5;
    #2 release r;
  end
endmodule

program watcher(input int i);
  initial begin
    #1 force i = 99;
    #2 release i;
  end
  initial begin
    #2 $display("program %0d", i);
    #2 $display("program %0d", i);
  end
endprogram

module top;
  int v = 1;
  real s = 1.5;
  child whole(v, s);
  child expr(v + 1, s * 2.0);
  child constant(7, 0.5);
  watcher w(v);
  initial begin
    #2 v = 4;
    $display("%0d %0d %0d %0d", v, whole.i, expr.i, constant.i);
    $display("%0.1f %0.1f %0.1f %0.1f", s, whole.r, expr.r, constant.r);
    #2 $display("%0d %0d %0d %0d", v, whole.i, expr.i, constant.i);
    $display("%0.1f %0.1f %0.1f %0.1f", s, whole.r, expr.r, constant.r);
  end
endmodule
