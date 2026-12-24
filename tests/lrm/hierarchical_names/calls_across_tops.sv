// 23.6, 13.4.2: every caller, in any hierarchy, shares the callee's one set of variables.
module top;
  int x = 50;
  initial begin
    $display("top first %0d %0d", a.f(), b.f());
    a.bump(1);
    #3;
    $display("top later %0d %0d", a.f(), b.f());
    $display("top's own x %0d", x);
  end
endmodule

module a;
  int x = 10;

  function int f();
    static int n = 0;
    n++;
    return n;
  endfunction

  task bump(input int k);
    x = x + k;
  endtask

  initial begin
    #1;
    $display("a itself %0d", f());
    $display("a's x %0d", x);
  end
endmodule

module b;
  function int f();
    static int n = 100;
    n++;
    return n;
  endfunction
endmodule

module other;
  initial #2 $display("third top %0d", a.f());
endmodule
