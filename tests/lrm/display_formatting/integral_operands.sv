// Enumerations, packed structures and packed arrays are formatted as the
// vectors they are: an enumeration shows its value, not its name.
module top;
  typedef enum logic [7:0] {DASH = 8'h2d, CROSS = 8'h58} mark_t;
  typedef struct packed {
    logic [3:0] hi;
    logic [7:0] lo;
  } pair_t;
  mark_t e = CROSS;
  pair_t p = 12'ha5c;
  logic [1:0][3:0] m = 8'h3c;
  initial begin
    $display(e);
    $display("%0d %h %s", e, e, e);
    $display("%h %d", p, p);
    $display("%h", m);
    $displayb(m);
  end
endmodule
