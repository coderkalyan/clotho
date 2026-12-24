// 23.3.3.5: the elements of an array of reals go to the instances like vectors, and a real
// connected to a real port goes whole to each instance.
module top;
  real r[2] = '{1.5, -2.25};
  real k = 0.5;
  show u[1:0](r, k);
  initial begin
    #1;
    $display("elements 1 0: %0.2f %0.2f", u[1].r, u[0].r);
    $display("whole 1 0: %0.2f %0.2f", u[1].k, u[0].k);
  end
endmodule

module show(input var real r, input var real k);
endmodule
