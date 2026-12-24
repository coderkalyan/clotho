// 18.12: in a class method, std::randomize() without arguments is still the scope
// function. It changes neither the rand property nor the local variable, and the
// hooks of the class do not run.
class C;
  rand int p = 7;
  int hooks;

  function void pre_randomize();
    hooks++;
  endfunction

  function void post_randomize();
    hooks++;
  endfunction

  function void run();
    int v, ok;
    v = 3;
    ok = std::randomize();
    $display("ok=%0d p=%0d v=%0d hooks=%0d", ok, p, v, hooks);
  endfunction
endclass

module top;
  C o = new;

  initial o.run();
endmodule
