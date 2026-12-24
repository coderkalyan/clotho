// 8.10: static on a method concerns the class, not the lifetime of its
// variables, which stay automatic.
class C;
  static task t(int d);
    int mine;
    mine = mine + d;
    #d;
    $display("at %0d: d %0d, mine %0d", $time, d, mine);
  endtask
endclass

module top;
  initial
    fork
      C::t(1);
      C::t(2);
    join
endmodule
