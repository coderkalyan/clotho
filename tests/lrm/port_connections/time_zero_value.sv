// 23.3.3, 4.9.1: an implied continuous assignment is evaluated at time zero, so
// a source that never changes still reaches the sink.
module child(input var logic [3:0] p, output logic [3:0] q = 4'h9);
endmodule

module top;
  wire [3:0] w;
  child c(4'h6, w);

  initial begin
    #1 $display("constant in %h", c.p);
    $display("initialized out %h", w);
  end
endmodule
