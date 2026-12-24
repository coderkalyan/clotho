// A function called in bins may not read a variable from outside itself. The
// function and its use share a line, as either could be reported.
module test;
  bit [3:0] a;
  int lim;

  function automatic int f(); return lim; endfunction covergroup cg; cp: coverpoint a { bins b = {[0:f()]}; } endgroup cg c = new;
endmodule
