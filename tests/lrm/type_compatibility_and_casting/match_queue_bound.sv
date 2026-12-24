// Queues match by kind and element type; a maximum size is not part of the comparison.
module top;
  typedef int free_t [$];
  typedef int bounded_t [$:5];
  localparam bit same = type(free_t) == type(bounded_t);
  initial $display("bounded %b", same);
endmodule
