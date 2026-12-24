// 26.2, 6.6.7: a nettype and its resolution function live in a package; the nettype alone is imported.
package p;
  function automatic real total(input real drivers[]);
    total = 0.0;
    foreach (drivers[i]) total += drivers[i];
  endfunction
  nettype real sum_net with total;
endpackage

module top;
  import p::sum_net;
  sum_net s;
  assign s = 1.5;
  assign s = 2.0;
  initial #1 $display("sum %0.1f", s);
endmodule
