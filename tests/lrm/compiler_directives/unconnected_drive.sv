// `unconnected_drive pulls every bit of the unconnected input ports of the modules
// declared after it, nets and variables, wherever they are instantiated (22.9).
// Unconnected are an empty and a missing connection, by name or by order. An
// omitted port with a default value gets that value (23.2.2.4), but .d() leaves
// the port unconnected (23.3.2.2).
`unconnected_drive pull1
module up(input [3:0] a, input var logic [3:0] v, input d = 1'b0);
endmodule
`unconnected_drive pull0
module down(input [3:0] a, input var logic [3:0] v);
endmodule
`nounconnected_drive
module off(input [3:0] a, input var logic [3:0] v);
endmodule
module t;
  up u1(.a(), .v(), .d());
  up u2(.d(1'b0));
  up u3(, 4'b0101);
  down u4(.a(), .v());
  down u5(4'b0101);
  off u6(.a(), .v());
  initial begin
    #1;
    $display("pull1, empty: net %b, variable %b", u1.a, u1.v);
    $display("pull1, omitted: net %b, variable %b", u2.a, u2.v);
    $display("pull1, blank: net %b", u3.a);
    $display("default value, empty %b, omitted %b", u1.d, u3.d);
    $display("pull0, empty: net %b, variable %b", u4.a, u4.v);
    $display("pull0, end of list: variable %b", u5.v);
    $display("off: net %b, variable %b", u6.a, u6.v);
  end
endmodule
