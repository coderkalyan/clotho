// 26.2: the initializers of a package run although nothing refers to the package.
package p;
  function int start();
    $display("initializing");
    return 1;
  endfunction
  int value = start();
endpackage

module top;
  initial $display("running");
endmodule
