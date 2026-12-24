// 23.3.2.2 to 23.3.2.4: all three named forms use the name the port has in the port
// list, not the name of the net it is connected to inside the module.
module top;
  logic [7:0] outside = 8'h11, inside_net = 8'h22;
  sub u1(.outside(outside));
  sub u2(.outside);
  sub u3(.*);
  initial begin
    #1;
    $display("explicit: %h", u1.inside_net);
    $display(".name: %h", u2.inside_net);
    $display(".*: %h", u3.inside_net);
  end
endmodule

module sub(.outside(inside_net));
  input [7:0] inside_net;
endmodule
