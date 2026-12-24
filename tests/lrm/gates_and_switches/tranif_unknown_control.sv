// 28.8, 4.9.5: with an unknown control a net is x only if on and off give it different values.
module top;
  logic c;
  wire a, undriven, same, opposite;
  assign (strong1, strong0) a = 1'b1;
  assign (pull1, pull0) same = 1'b1;
  assign (pull1, pull0) opposite = 1'b0;
  tranif1 t1 (a, undriven, c);
  tranif1 t2 (a, same, c);
  tranif1 t3 (a, opposite, c);
  task show;
    #1 $display("c=%b a=%b undriven=%b same=%b opposite=%b", c, a, undriven, same, opposite);
  endtask
  initial begin
    c = 1'b0; show;
    c = 1'bx; show;
    c = 1'b1; show;
    c = 1'bz; show;
  end
endmodule
