// 23.8: an upward name can denote an object of another type in each copy of a module.
module probe;
  function bit halves();
    return x.v / 2 * 2 == x.v;
  endfunction
endmodule

module int_leaf;
  int v = 5;
endmodule

module real_leaf;
  real v = 5.0;
endmodule

module p1;
  int_leaf x();
  probe c();
endmodule

module p2;
  real_leaf x();
  probe c();
endmodule

module top;
  p1 a();
  p2 b();
  initial begin
    #1;
    $display("int %0d", a.c.halves());
    $display("real %0d", b.c.halves());
  end
endmodule
