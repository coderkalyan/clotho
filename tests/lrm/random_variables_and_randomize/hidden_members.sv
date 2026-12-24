// 18.6.1: randomize() covers all active random variables of the object, also
// the inherited ones and those the caller cannot access.
class Base;
  local rand bit [7:0] a;
  protected rand bit [7:0] b;
  constraint ka { a == 81; }
  function int get_a();
    return a;
  endfunction
endclass

class Derived extends Base;
  local rand bit [7:0] c;
  constraint kb { b == 82; }
  constraint kc { c == 83; }
  function int get_b();
    return b;
  endfunction
  function int get_c();
    return c;
  endfunction
endclass

module top;
  Derived p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d", ok);
    $display("inherited local %0d", p.get_a());
    $display("inherited protected %0d", p.get_b());
    $display("local %0d", p.get_c());
  end
endmodule
