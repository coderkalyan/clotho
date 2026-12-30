// 8.25, 6.20.2: a parameter without a type takes the type of its value, so 1 and 1.0 give two
// specializations, each with static properties of its own.
package p;
  class c #(parameter V = 0);
    static int x;
  endclass
endpackage

package a;
  function int f();
    p::c#(1)::x = 5;
    return p::c#(1)::x;
  endfunction
endpackage

package b;
  function int f();
    p::c#(1.0)::x = 6;
    return p::c#(1.0)::x;
  endfunction
endpackage

module top;
  initial begin
    $display("%0d %0d", a::f(), b::f());
    $display("%0d %0d", p::c#(1)::x, p::c#(1.0)::x);
  end
endmodule
