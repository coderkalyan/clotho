// Unpacked arrays match by kind, bounds, index type and matching element type.
module top;
  typedef byte bytes_t [4];
  typedef bit signed [7:0] vectors_t [0:3];
  typedef byte descending_t [3:0];
  typedef logic inner_down_t [][2:0];
  typedef logic inner_up_t [][0:2];
  typedef int dynamic_t [];
  typedef int queue_t [$];
  typedef int by_int_t [int];
  typedef int by_vector_t [bit signed [31:0]];
  typedef int by_byte_t [byte];
  localparam bit element = type(bytes_t) == type(vectors_t);
  localparam bit bounds = type(bytes_t) == type(descending_t);
  localparam bit inner = type(inner_down_t) == type(inner_up_t);
  localparam bit kind = type(dynamic_t) == type(queue_t);
  localparam bit same_index = type(by_int_t) == type(by_vector_t);
  localparam bit other_index = type(by_int_t) == type(by_byte_t);
  initial begin
    $display("element %b", element);
    $display("bounds %b", bounds);
    $display("inner %b", inner);
    $display("kind %b", kind);
    $display("same index %b", same_index);
    $display("other index %b", other_index);
  end
endmodule
