// 26.3, 23.3.1, 6.21: separate top-level modules share the state of a package and of $unit.
package p;
  int runs;
  function int start();
    runs++;
    return 41;
  endfunction
  class tally;
    static int total = start();
  endclass
  int shared = 100;
  function int ticket();
    static int n = 0;
    n++;
    return n;
  endfunction
endpackage

int unit_shared = 10;

module one;
  import p::*;
  initial begin
    $display("one runs %0d", runs);
    $display("one total %0d", tally::total);
    $display("one ticket %0d", ticket());
    $display("one ticket %0d", ticket());
    tally::total = 99;
    shared = 42;
    unit_shared++;
  end
endmodule

module two;
  import p::*;
  initial begin
    #1;
    $display("two runs %0d", runs);
    $display("two total %0d", tally::total);
    $display("two ticket %0d", ticket());
    $display("two shared %0d", shared);
    $display("two unit %0d", unit_shared);
  end
endmodule
