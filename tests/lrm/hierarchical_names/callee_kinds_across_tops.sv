// 23.6, 13.4.2: subroutines at each place in another top-level module, called from both.
module top;
  int v;

  initial begin
    $display("top: in a child %0d", a.u.f());
    $display("top: in a generate block %0d", a.g.h());
    a.u.t(v);
    $display("top: output argument %0d", v);
    $display("top: automatic %0d", a.fresh());
    #2;
    $display("top: in a child %0d", a.u.f());
    $display("top: in a generate block %0d", a.g.h());
    a.u.t(v);
    $display("top: output argument %0d", v);
    $display("top: automatic %0d", a.fresh());
  end
endmodule

module a;
  int w;
  leaf u();

  if (1) begin : g
    function int h();
      static int k = 100;
      k++;
      return k;
    endfunction
  end

  function automatic int fresh();
    int r;
    r = r + 1;
    return r;
  endfunction

  initial begin
    #1;
    $display("a: in a child %0d", u.f());
    $display("a: in a generate block %0d", g.h());
    u.t(w);
    $display("a: output argument %0d", w);
  end
endmodule

module leaf;
  function int f();
    static int n = 0;
    n++;
    return n;
  endfunction

  task t(output int v);
    static int m = 10;
    m++;
    v = m;
  endtask
endmodule
