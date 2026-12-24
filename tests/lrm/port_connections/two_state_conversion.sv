// 23.3.3, 23.3.3.8: a 2-state sink turns x and z into 0. A 4-state variable keeps
// both when a net drives it, through an input or an output port.
module child(input var bit [3:0] b, input var logic [3:0] l,
             output wire [3:0] n, output wire [3:0] m);
  assign n = 4'b1xz0;
  assign m = 4'b1xz0;
endmodule

module top;
  wire [3:0] w = 4'b1xz0;
  bit [3:0] two;
  logic [3:0] four;
  child c(w, w, two, four);

  initial begin
    #1 $display("2-state port %b", c.b);
    $display("4-state port %b", c.l);
    $display("2-state outside %b", two);
    $display("4-state outside %b", four);
  end
endmodule
