// 13.5.3: a default is evaluated in the scope that contains the subroutine declaration, so it
// cannot read an earlier output formal, which has no value when the arguments are evaluated.
module t;
  task show(output int o, input int b = o);
    o = b;
  endtask
  int x;
  initial show(x, 1);
endmodule
