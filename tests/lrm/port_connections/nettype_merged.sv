// 23.3.3: ports whose two sides have matching user-defined nettypes merge them
// into one net, resolved once over all the drivers. The average of 1, 2 and 6 is
// 3; resolving 2 and 6 inside the child first would give 2.5.
function automatic real average(input real driver[]);
  average = 0.0;
  foreach (driver[k]) average += driver[k];
  if (driver.size() > 0) average /= driver.size();
endfunction

nettype real avg_net with average;

module source(output avg_net o);
  assign o = 2.0;
  assign o = 6.0;
endmodule

module sink(input avg_net p);
endmodule

module top;
  avg_net n;
  assign n = 1.0;
  source s(n);
  sink k(n);

  initial #1 $display("%0.1f %0.1f %0.1f", n, s.o, k.p);
endmodule
