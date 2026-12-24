typedef union packed {
  rand bit [3:0] a;
  bit [3:0] b;
} pu_t;

module top;
  initial $display("run");
endmodule
