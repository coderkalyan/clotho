// 3.13: a package is one name space for its variables, functions and other items.
package p;
  int a;
  function void a(); endfunction
endpackage

module top;
  initial $display("done");
endmodule
