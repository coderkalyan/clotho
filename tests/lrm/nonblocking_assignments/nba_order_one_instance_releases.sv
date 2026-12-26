// 4.6 b), 9.4.5, 15.5.1: the order of the updates of one instance does not depend on
// whether anything waits for the variables of another instance of the module.
module leaf;
  logic a = 0, b = 0;

  initial #1 begin
    b <= 1;
    a <= 1;
  end
endmodule

module top;
  leaf i0 ();
  leaf i1 ();
  int x = 0;

  initial begin
    x <= @(posedge i1.a) 1;
    x <= @(posedge i1.b) 2;
    #2 $display("%0d", x);
  end
endmodule
