// 11.4.14.2: a type as slice_size means the number of bits in that type.
module top;
  typedef struct packed {
    logic [3:0] hi;
    logic [7:0] lo;
  } pair_t;
  logic [23:0] a = 24'h123456;
  logic [23:0] r;
  initial begin
    r = {<<byte{a}};
    $display("byte %h", r);
    r = {<<pair_t{a}};
    $display("pair_t %h", r);
  end
endmodule
