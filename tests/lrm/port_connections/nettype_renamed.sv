// 6.22.6, 23.3.3: a nettype that renames another matches it, so nets declared
// with the two names may be connected and become one net.
function automatic real sum(input real driver[]);
  sum = 0.0;
  foreach (driver[k]) sum += driver[k];
endfunction

nettype real sum_net with sum;
nettype sum_net other_net;

module source(output other_net o);
  assign o = 4.0;
endmodule

module top;
  sum_net n;
  assign n = 2.0;
  source s(n);

  initial #1 $display("%0.1f", n);
endmodule
