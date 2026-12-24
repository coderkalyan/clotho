// 20.10: a package may hold a severity task inside a function; uncalled, it reports nothing.
package p;
  function void report();
    $info("called");
  endfunction
endpackage
module top;
  initial $display("simulated");
endmodule
