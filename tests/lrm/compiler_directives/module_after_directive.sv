// A design element may follow a directive on the same line (22.2). The directive
// already has its effect there (5.6.4).
`resetall module a; initial $display("a"); endmodule
`default_nettype wand module b; assign w = 1'b1, w = 1'b0; initial #1 $display("b %b", w); endmodule
`unconnected_drive pull1 module c(input i); initial #2 $display("c %b", i); endmodule
`nounconnected_drive module d(input i); initial #3 $display("d %b", i); endmodule
`default_nettype wire module t; c u1(.i()); d u2(.i()); endmodule
