// An input port without a net type is a net of the default net type (23.2.2.3), and
// under `default_nettype none there is none (22.8).
`default_nettype none
module leaf(input a);
endmodule
module t;
endmodule
