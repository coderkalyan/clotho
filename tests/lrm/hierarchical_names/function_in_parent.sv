// 23.8.1: a function not found in the module is the one of the parent instance.
module child;
  int r;
  initial #1 r = f();
endmodule

module mid #(parameter int ID = 0);
  int v = ID;
  child c();

  function int f();
    return v;
  endfunction
endmodule

module top;
  mid #(10) x();
  mid #(20) y();
  initial begin
    #2;
    $display("x %0d", x.c.r);
    $display("y %0d", y.c.r);
  end
endmodule
