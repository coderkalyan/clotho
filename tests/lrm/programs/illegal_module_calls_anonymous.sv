// 24.6: a function of an anonymous program in a package is accessible only to
// programs.
package pk;
  program;
    function int f();
      return 5;
    endfunction
  endprogram
endpackage

module top;
  int y;
  initial y = pk::f();
endmodule
