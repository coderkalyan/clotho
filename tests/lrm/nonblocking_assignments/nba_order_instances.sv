// 4.6 b), 10.4.2, 9.4.5: updates in several instances have one order, whether the
// instance's own task or a hierarchical name makes the assignment.
module leaf;
  logic s = 0;

  task rise;
    s <= 1;
  endtask
endmodule

module top;
  leaf u0 ();
  leaf u1 ();
  logic a = 0;
  int p = 0, q = 0, r = 0, t = 0;

  initial begin
    p <= @(posedge u1.s) 1;
    p <= @(posedge a) 2;
    q <= @(posedge a) 1;
    q <= @(posedge u0.s) 2;
    #1 u1.rise();
    a <= 1;
    u0.rise();
    #1 $display("second, variable, first %0d %0d", p, q);

    u0.s = 0;
    u1.s = 0;
    a = 0;
    r <= @(posedge u0.s) 1;
    r <= @(posedge a) 2;
    t <= @(posedge a) 1;
    t <= @(posedge u1.s) 2;
    #1 u0.s <= 1;
    a <= 1;
    u1.s <= 1;
    #1 $display("first, variable, second %0d %0d", r, t);
  end
endmodule
