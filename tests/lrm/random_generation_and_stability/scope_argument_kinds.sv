// 18.12, 18.12.1: the arguments of std::randomize() are its random variables, whatever kind
// of variable each is and however the constraint block names it. Each constraint asks for a
// value the variable does not hold, so a name taken for a state variable fails the call.
package pkg;
  int in_package;
endpackage

module top;
  import pkg::*;
  typedef struct { int a; int b; } pair_t;

  class C;
    int prop;
    int parts[3];
    static int shared;
    function void go();
      int ok;
      ok = std::randomize(prop) with { this.prop == 1; };
      $display("property %0d %0d", ok, prop);
      ok = std::randomize(this.prop) with { prop == 2; };
      $display("this.property %0d %0d", ok, prop);
      ok = std::randomize(shared) with { C::shared == 3; };
      $display("static property %0d %0d", ok, shared);
      ok = std::randomize(this.parts[1]) with { parts[1] == 4; };
      $display("element of a property %0d %0d", ok, parts[1]);
    endfunction
  endclass

  int in_module, i, ok;
  int grid[2][3];
  int q[$];
  int keyed[string];
  pair_t p;

  function automatic int result();
    int ok = std::randomize(result) with { result == 8; };
    $display("return variable %0d", ok);
  endfunction

  initial begin
    automatic C c = new;
    ok = std::randomize(in_module) with { local::in_module == 12; };
    $display("module %0d %0d", ok, in_module);
    ok = std::randomize(in_package) with { pkg::in_package == 13; };
    $display("package %0d %0d", ok, in_package);
    $display("returned %0d", result());
    c.go();
    i = 2;
    ok = std::randomize(grid[1][i]) with { grid[1][i] == 18; };
    $display("element of two dimensions %0d %0d", ok, grid[1][2]);
    q = '{0, 0};
    ok = std::randomize(q[$]) with { q[$] == 19; };
    $display("last of a queue %0d %0d", ok, q[1]);
    ok = std::randomize(keyed["k"]) with { keyed["k"] == 20; };
    $display("associative %0d %0d", ok, keyed["k"]);
    ok = std::randomize(p.b) with { p.b == 21; };
    $display("member %0d %0d", ok, p.b);
  end
endmodule
