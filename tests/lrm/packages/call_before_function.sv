// 26.3, 23.8.1 example 2: a call prefers a function declared later in its scope to a wildcard import.
package p;
  function int f();
    return 1;
  endfunction
endpackage

module same_scope;
  import p::*;
  initial $display("module f %0d", f());
  function int f();
    return 2;
  endfunction
endmodule

module nested_scope;
  import p::*;
  if (1) begin : b
    initial #1 $display("block f %0d", f());
    function int f();
      return 3;
    endfunction
  end
endmodule

module top;
  same_scope u1();
  nested_scope u2();
endmodule
