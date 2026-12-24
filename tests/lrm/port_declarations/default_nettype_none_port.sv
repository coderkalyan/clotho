// A non-ANSI port without a net declaration is an implicit net, which none forbids.
`default_nettype none
module m(a); input a; endmodule
