// 18.8: rand_mode() on an array without an index affects all its elements, and
// rand_mode() on an object affects all its variables. Inactive elements keep their
// values, and the other variables are still drawn.
module top;
  class C;
    rand int d[];
    rand int q[$];
  endclass

  C p = new;
  int d_was[], q_was[];

  function automatic int changed(int now[], int was[]);
    int n = 0;
    foreach (now[i]) if (now[i] != was[i]) n++;
    return n;
  endfunction

  task draw(string name);
    int ok;
    d_was = p.d;
    q_was = p.q;
    ok = p.randomize();
    $display("%s: ok=%0d d=%0d/%0d q=%0d/%0d", name, ok,
             changed(p.d, d_was), p.d.size(), changed(p.q, q_was), p.q.size());
  endtask

  initial begin
    p.d = new[8];
    repeat (6) p.q.push_back(3);
    p.d.rand_mode(0);
    draw("d off");
    p.q.rand_mode(0);
    draw("both off");
    p.d.rand_mode(1);
    draw("d on");
    p.q.rand_mode(1);
    draw("both on");
    p.rand_mode(0);
    draw("object off");
    p.rand_mode(1);
    draw("object on");
  end
endmodule
