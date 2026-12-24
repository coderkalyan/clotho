// 28.8, 4.9.5: a switch that is on joins nets of one user-defined net type into a single
// resolved net. An x or z control turns it off.
module top;
  function automatic real add(input real driver[]);
    real total = 0.0;
    foreach (driver[i]) total += driver[i];
    return total;
  endfunction
  nettype real sum_net with add;
  sum_net a, b, e, f;
  real ra = 1.0, rb = 2.0;
  logic c;
  assign a = ra;
  assign b = rb;
  assign e = ra;
  assign f = rb;
  tranif1 t1 (a, b, c);
  tran t2 (e, f);
  task show;
    #1 $display("tranif1 c=%b %0.1f %0.1f", c, a, b);
  endtask
  initial begin
    c = 1'b1; show;
    c = 1'bx; show;
    c = 1'b1; show;
    c = 1'bz; show;
    c = 1'b1; show;
    c = 1'b0; show;
    $display("tran        %0.1f %0.1f", e, f);
  end
endmodule
