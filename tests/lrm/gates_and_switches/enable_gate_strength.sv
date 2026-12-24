// 28.3.2, 28.6: the declared strengths also apply to L, H and x outputs of three-state gates.
module top;
  logic d, c;
  wire o1, o2;
  bufif1 (pull1, weak0) g1 (o1, d, c);
  notif1 (pull1, weak0) g2 (o2, d, c);
  task show;
    #1 $display("d=%b c=%b : bufif1=%v notif1=%v", d, c, o1, o2);
  endtask
  initial begin
    d = 1'b0; c = 1'b1; show;
    d = 1'b1; c = 1'b1; show;
    d = 1'b0; c = 1'bx; show;
    d = 1'b1; c = 1'bx; show;
    d = 1'bx; c = 1'b1; show;
  end
endmodule
