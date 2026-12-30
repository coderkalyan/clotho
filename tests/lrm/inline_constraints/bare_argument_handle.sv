// A randomize() call without a receiver is made on `this`: a rand handle that is its
// argument names a random property of `this`, whose class the block's names are looked up
// in (18.6.1, 18.7, 18.11).
module t;
  class Node;
    int lim = 99;
    rand int x = 1;
    function void pre_randomize();
      $write("node ");
    endfunction
  endclass

  class C;
    int lim = 5;
    int x = 6;
    rand Node next = new;
    function void pre_randomize();
      $write("C ");
    endfunction
    function void run();
      int ok;
      ok = randomize(next) with { lim == 5; };
      $display("true %0d", ok);
      ok = randomize(next) with { lim == 99; };
      $display("false %0d", ok);
      ok = randomize(next) with { x == 6; next.lim == 99; };
      $display("own x %0d %0d", ok, x);
      ok = randomize(next);
      $display("no block %0d", ok);
    endfunction
  endclass

  C c;

  initial begin
    c = new;
    c.run();
  end
endmodule
