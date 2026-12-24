// 10.4.2, 6.21: the lifetime of the variable decides, not where it is declared:
// static locals of a block and of an automatic task are legal targets.
module top;
  task automatic keep(input int v);
    static int s;
    s <= v;
    #1 $display("task s=%0d", s);
  endtask

  initial begin
    static int a;
    automatic int k = 3;
    a <= k;
    k = 4;
    #1 $display("block a=%0d", a);
    keep(6);
  end
endmodule
