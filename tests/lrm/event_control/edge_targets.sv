// 9.4.2 and Table 9-2: an edge is that of the expression's LSB, wherever that
// bit is stored and however its value is reached.
class Item;
  logic c;
  logic v;

  function logic get();
    return v;
  endfunction
endclass

module child(input logic p);
  always @(posedge p) $display("input port at %0d", $time);
endmodule

module top;
  struct packed {
    logic [1:0] hi;
    logic [1:0] lo;
  } ps = '0;
  logic [1:0] arr [2] = '{2'b00, 2'b01};
  int i = 0;
  Item o = new;
  logic gate_in = 0, port_in = 0;
  wire gate_out;
  string changes, rises, falls, edges;

  buf (gate_out, gate_in);
  child u(.p(port_in));

  always @(posedge ps.hi) $display("packed member at %0d", $time);
  always @(posedge arr[i][0]) $display("bit of an element at %0d", $time);
  always @(posedge o.c) $display("property, posedge at %0d", $time);
  always @(negedge o.c) $display("property, negedge at %0d", $time);
  always @(posedge gate_out) $display("gate output at %0d", $time);

  always @(o.get()) changes = {changes, $sformatf(" %0d", $time)};
  always @(posedge o.get()) rises = {rises, $sformatf(" %0d", $time)};
  always @(negedge o.get()) falls = {falls, $sformatf(" %0d", $time)};
  always @(edge o.get()) edges = {edges, $sformatf(" %0d", $time)};

  initial begin
    #1 ps.lo = 2'b11;   // another member
    #1 ps.hi = 2'b10;   // not the member's LSB
    #1 ps.hi = 2'b11;   // t=3
    #1 i = 1;           // t=4, 0 to 1
    #1 arr[0] = 2'b01;  // not selected
    #1 arr[1] = 2'b00;
    #1 arr[1] = 2'b01;  // t=7
    #1 o.c = 1'bx;      // was x
    #1 o.c = 1'b0;      // t=9
    #1 o.c = 1'b1;      // t=10
    #1 gate_in = 1;     // t=11
    #1 port_in = 1;     // t=12
    #1 o.v = 1'bz;      // t=13, from x
    #1 o.v = 1'b1;
    #1 o.v = 1'bx;
    #1 o.v = 1'b0;
    #1 o.v = 1'bz;      // t=17
    #1 $display("method result, change:%s", changes);
    $display("method result, posedge:%s", rises);
    $display("method result, negedge:%s", falls);
    $display("method result, edge:%s", edges);
  end
endmodule
