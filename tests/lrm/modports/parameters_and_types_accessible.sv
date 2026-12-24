// 25.10: objects that cannot be listed in a modport remain accessible through a
// port that has a modport: a parameter, a type, an enumeration name.
interface bus;
  localparam int depth = 12;
  typedef logic [3:0] nibble_t;
  typedef enum {RED, GREEN} colour_t;
  logic [7:0] v = 8'hab;
  modport mp (input v);
endinterface

module show (bus.mp p);
  typedef p.nibble_t nib;
  nib n;
  initial begin
    #1 n = '1;
    $display("parameter: %0d", p.depth);
    $display("type: %b", n);
    $display("enumeration name: %0d", p.GREEN);
    $display("listed item: %h", p.v);
  end
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
