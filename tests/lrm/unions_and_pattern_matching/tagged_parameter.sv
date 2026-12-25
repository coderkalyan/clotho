module test;
  typedef union tagged packed { void None; bit [7:0] Narrow; } u_t;
  localparam u_t P = tagged Narrow 8'hab;
  initial $display("done");
endmodule
