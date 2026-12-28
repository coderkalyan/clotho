// 18.6.3, 18.8: a static rand array is one variable for every instance, and its rand_mode is one
// flag for all of them, so switching it off through one object leaves it alone for the others.
module top;
  class A;
    static rand int d[];
    rand int x;
  endclass

  A a = new, b = new;
  int ok;

  function automatic int drawn();
    int n = 0;
    foreach (A::d[i]) if (A::d[i] != 0) n++;
    return n;
  endfunction

  initial begin
    A::d = new[4];
    ok = a.randomize();
    $display("ok=%0d size=%0d drawn=%0d", ok, A::d.size(), drawn());
    A::d = new[4];
    a.d.rand_mode(0);
    ok = b.randomize();
    $display("off ok=%0d drawn=%0d", ok, drawn());
    a.d.rand_mode(1);
    ok = b.randomize();
    $display("on ok=%0d drawn=%0d", ok, drawn());
  end
endmodule
