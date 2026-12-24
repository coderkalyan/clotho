// 23.3.3: if only one side of an input or output port has a user-defined
// nettype, the connection is a continuous assignment: an output variable is one
// driver of the net outside, and a resolved net drives a variable.
function automatic real sum(input real driver[]);
  sum = 0.0;
  foreach (driver[k]) sum += driver[k];
endfunction

nettype real sum_net with sum;

module source(input var real i, output real o);
  assign o = i;
endmodule

module sink(input var real p);
endmodule

module net_source(output sum_net o);
  assign o = 1.0;
  assign o = 0.5;
endmodule

module top;
  real a = 2.0;
  sum_net n;
  real v;
  source s0(a, n);
  source s1(4.0, n);
  sink k(n);
  net_source r(v);

  initial begin
    #1 $display("net %0.1f, input variable %0.1f", n, k.p);
    a = 3.0;
    #1 $display("net %0.1f, input variable %0.1f", n, k.p);
    $display("variable outside %0.1f", v);
  end
endmodule
