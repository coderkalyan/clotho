// 26.3: a call in a package finds a function declared later in the package.
package p;
  function int first();
    return second() + 1;
  endfunction
  function int second();
    return 10;
  endfunction
endpackage

module top;
  initial $display("first %0d", p::first());
endmodule
