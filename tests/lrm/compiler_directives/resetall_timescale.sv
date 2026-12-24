// `resetall resets `timescale (22.3, 22.7), so a has a time scale and t has none.
// Either all design elements shall have one or none (3.14.2.3).
`timescale 1ns/1ns
module a; endmodule
`resetall
module t; a u(); endmodule
