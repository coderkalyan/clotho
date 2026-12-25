// 18.12: in a class method std::randomize is still the scope function. It does
// not randomize the object, apply its constraints or call its hooks, and a
// local variable that hides a property is the one it sets.
module top;
  class C;
    rand int p = 7;
    int      x = 9;
    constraint c { p == 1; }

    function void pre_randomize();
      $display("pre_randomize called");
    endfunction

    function void post_randomize();
      $display("post_randomize called");
    endfunction

    function void local_variable();
      int v, ok;
      ok = std::randomize(v) with { v == p + 1; };
      $display("local variable: ok=%0d v=%0d p=%0d", ok, v, p);
    endfunction

    function void hidden_property();
      int x, ok;
      ok = std::randomize(x) with { x == 3; };
      $display("hidden property: ok=%0d local=%0d property=%0d", ok, x, this.x);
    endfunction
  endclass

  C o;

  initial begin
    o = new;
    o.local_variable();
    o.hidden_property();
  end
endmodule
