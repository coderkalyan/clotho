// 24.3, 24.5, 24.6: a program may refer to the variables, nets and parameters of
// another program, add a driver to one of its nets, and call its tasks and
// functions.
module top;
  p1 u1();
  p2 u2();
endmodule

program p1;
  assign top.u2.n = 3'b1z0;
  initial begin
    #1 $display("read %0d", top.u2.x);
    $display("net %b", top.u2.n);
    $display("parameter %0d", top.u2.W);
    top.u2.x = 5;
    top.u2.show();
    $display("function %0d", top.u2.twice(4));
  end
endprogram

program p2;
  parameter int W = 6;
  int x = 3;
  wire [2:0] n;
  assign n = 3'bz01;
  task show();
    $display("task x=%0d", x);
  endtask
  function int twice(int n);
    return 2 * n;
  endfunction
endprogram
