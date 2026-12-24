// 8.5, 11.5.1, 6.20.2: bits, elements and members can be selected from a
// parameter reached through a handle, also with a variable index.
class C;
  typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;
  localparam logic [15:0] BITS = 16'ha5c3;
  localparam int LIST[3] = '{10, 20, 30};
  localparam pair_t PAIR = 8'h9e;
endclass

module top;
  C c;
  int i;
  initial begin
    c = new;
    i = 6;
    $display("bit %b", c.BITS[i]);
    i = 2;
    $display("bit %b", c.BITS[i]);
    $display("part %h", c.BITS[11:8]);
    $display("indexed part %h", c.BITS[4 * i +: 8]);
    $display("element %0d", c.LIST[i]);
    $display("member %h", c.PAIR.hi);
  end
endmodule
