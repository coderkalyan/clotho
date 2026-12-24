// A packed struct declared in an interface is a different type in each instance; a name for a
// vector is not.
interface intf;
  typedef struct packed {bit [3:0] a;} struct_t;
  typedef bit [3:0] vector_t;
endinterface
module sub(intf p1, intf p2);
  typedef p1.struct_t struct1_t;
  typedef p2.struct_t struct2_t;
  typedef p1.vector_t vector1_t;
  typedef p2.vector_t vector2_t;
  localparam bit structs = type(struct1_t) == type(struct2_t);
  localparam bit vectors = type(vector1_t) == type(vector2_t);
  initial begin
    $display("struct %b", structs);
    $display("vector %b", vectors);
  end
endmodule
module top;
  intf i1();
  intf i2();
  sub s(i1, i2);
endmodule
