// A function called in bins may not keep state from one call to the next. The
// function and its use share a line, as either could be reported.
module test;
  bit [3:0] a;

  function static int f(); int n; n = n + 1; return n; endfunction covergroup cg; cp: coverpoint a { bins b = {[0:f()]}; } endgroup cg c = new;
endmodule
