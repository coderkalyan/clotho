// 8.9, 10.6.2, 23.3.3: a static property reached through a port is the one variable of
// its class. Each one here is assigned in one way only.
class holder;
  static logic [1:0] v;
  static logic s;
endclass

module child(ref logic [1:0] r);
  initial #1 force r = 2'b10;
endmodule

module source(output logic o);
  assign o = 1'b1;
endmodule

module top;
  holder h = new;
  child u(.r(holder::v));
  source w(.o(h.s));
  initial begin
    holder::v = 2'b01;
    #2 $display("through the port %b", holder::v);
    release holder::v;
    force holder::v = 2'b11;
    #1 $display("by name %b", holder::v);
    force holder::s = 1'b0;
    #1 $display("forced %b", holder::s);
    release holder::s;
    #1 $display("released %b", h.s);
  end
endmodule
