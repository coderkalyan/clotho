// 18.11: naming an array in the arguments makes it random for that call even
// when rand_mode() has made it inactive, and it is inactive again afterwards.
module top;
  class C;
    rand int d[];
  endclass

  C p = new;
  int was[];
  int ok;

  task show(string name);
    int n;
    n = 0;
    foreach (p.d[i]) if (p.d[i] != was[i]) n++;
    $display("%s: ok=%0d changed=%0d", name, ok, n);
    was = p.d;
  endtask

  initial begin
    p.d = new[8];
    was = p.d;
    p.d.rand_mode(0);
    ok = p.randomize(d);
    show("randomize(d)");
    ok = p.randomize();
    show("randomize()");
  end
endmodule
