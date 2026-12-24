// 28.8: between user-defined net types x and z mean off, so a control going there takes the
// turn-off delay. The smaller delay applies only between built-in net types.
module top;
  function automatic real add(input real driver[]);
    real total = 0.0;
    foreach (driver[i]) total += driver[i];
    return total;
  endfunction
  nettype real sum_net with add;
  sum_net a, b;
  real ra = 1.0, rb = 2.0;
  logic c = 1'b1;
  assign a = ra;
  assign b = rb;
  tranif1 #(2, 6) t1 (a, b, c);
  initial begin
    #20 c = 1'bx;
    #4 $display("x+4 %0.1f %0.1f", a, b);
    #4 $display("x+8 %0.1f %0.1f", a, b);
    #12 c = 1'b1;
    #20 c = 1'bz;
    #4 $display("z+4 %0.1f %0.1f", a, b);
    #4 $display("z+8 %0.1f %0.1f", a, b);
  end
endmodule
